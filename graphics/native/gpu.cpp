#include "gpu.hpp"
#include "gpu_policy.hpp"
#include "gpu_shaders.hpp"
#include "resources.hpp"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <gbm.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <new>
#include <poll.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

namespace orca {

struct gpu_buffer {
    uint32_t handle = 0, framebuffer = 0;
    GLuint target = 0, storage = 0;
};

struct gpu_backend {
    unique_fd render, kms;
    gbm_device *device = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    PFNEGLCREATEIMAGEKHRPROC create_image = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image = nullptr;
    PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC image_storage = nullptr;
    PFNEGLCREATESYNCKHRPROC create_sync = nullptr;
    PFNEGLCLIENTWAITSYNCKHRPROC wait_sync = nullptr;
    PFNEGLDESTROYSYNCKHRPROC destroy_sync = nullptr;
    std::array<gpu_buffer, 2> buffers;
    GLuint program = 0, texture = 0, vertices = 0;
    uint32_t width = 0, height = 0, crtc = 0, saved_framebuffer = 0;
    std::array<uint32_t, 16> connectors{};
    int connector_count = 0;
    drmModeModeInfo mode{};
    unsigned int next = 0;
    bool initialized = false, presented = false, restored = false;
    uint64_t sequence = 0;
    char renderer[96]{};

    ~gpu_backend();
    int restore() noexcept;
};

static int fail(const char **stage, const char *name, int error) noexcept
{
    *stage = name;
    return error;
}

static int64_t milliseconds() noexcept
{
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return 0;
    return int64_t(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
}

static int open_node(unique_fd &descriptor, const char *path, bool render,
                      const char *driver) noexcept
{
    unsigned int number;
    if (!gpu_node_path(path, render, number))
        return -EINVAL;
    descriptor.reset(open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (descriptor.get() < 0)
        return -errno;
    struct stat status;
    if (fstat(descriptor.get(), &status) < 0)
        return -errno;
    if (!S_ISCHR(status.st_mode) || major(status.st_rdev) != 226 || minor(status.st_rdev) != number)
        return -ENODEV;
    drmVersionPtr version = drmGetVersion(descriptor.get());
    if (!version)
        return -ENODEV;
    const bool matches = version->name && version->name_len == int(std::strlen(driver)) &&
                         !std::memcmp(version->name, driver, std::strlen(driver));
    drmFreeVersion(version);
    return matches ? 0 : -ENODEV;
}

static int discover_display(gpu_backend &backend, const char **stage) noexcept
{
    const int descriptor = backend.kms.get();
    if (drmIsMaster(descriptor) != 1 && drmSetMaster(descriptor) != 0)
        return fail(stage, "kms-master", -EACCES);
    uint64_t capability = 0;
    if (drmGetCap(descriptor, DRM_CAP_DUMB_BUFFER, &capability) != 0 || !capability)
        return fail(stage, "dumb-buffers", -ENOTSUP);
    capability = 0;
    if (drmGetCap(descriptor, DRM_CAP_PRIME, &capability) != 0 || !(capability & DRM_PRIME_CAP_EXPORT))
        return fail(stage, "dma-buf-export", -ENOTSUP);
    std::unique_ptr<drmModeRes, decltype(&drmModeFreeResources)> resources(
        drmModeGetResources(descriptor), drmModeFreeResources);
    if (!resources || resources->count_crtcs != 1 || resources->count_connectors < 1 ||
        resources->count_connectors > int(backend.connectors.size()))
        return fail(stage, "kms-resources", -ENOTSUP);
    backend.crtc = resources->crtcs[0];
    std::unique_ptr<drmModeCrtc, decltype(&drmModeFreeCrtc)> current(
        drmModeGetCrtc(descriptor, backend.crtc), drmModeFreeCrtc);
    if (!current || !current->mode_valid || !current->buffer_id || current->x || current->y ||
        current->mode.hdisplay != backend.width || current->mode.vdisplay != backend.height)
        return fail(stage, "active-mode", -ENOTSUP);
    backend.mode = current->mode;
    backend.saved_framebuffer = current->buffer_id;
    for (int index = 0; index < resources->count_connectors; ++index) {
        std::unique_ptr<drmModeConnector, decltype(&drmModeFreeConnector)> connector(
            drmModeGetConnector(descriptor, resources->connectors[index]), drmModeFreeConnector);
        if (!connector || !connector->encoder_id)
            continue;
        std::unique_ptr<drmModeEncoder, decltype(&drmModeFreeEncoder)> encoder(
            drmModeGetEncoder(descriptor, connector->encoder_id), drmModeFreeEncoder);
        if (encoder && encoder->crtc_id == backend.crtc)
            backend.connectors[backend.connector_count++] = connector->connector_id;
    }
    return backend.connector_count ? 0 : fail(stage, "active-connectors", -ENOTSUP);
}

static int initialize_egl(gpu_backend &backend, const char **stage) noexcept
{
    backend.device = gbm_create_device(backend.render.get());
    if (!backend.device)
        return fail(stage, "gbm-device", -ENODEV);
    auto platform_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (!platform_display)
        return fail(stage, "egl-platform-gbm", -ENOTSUP);
    backend.display = platform_display(EGL_PLATFORM_GBM_KHR, backend.device, nullptr);
    EGLint major, minor;
    if (backend.display == EGL_NO_DISPLAY || !eglInitialize(backend.display, &major, &minor))
        return fail(stage, "egl-initialize", -ENODEV);
    backend.initialized = true;
    const char *extensions = eglQueryString(backend.display, EGL_EXTENSIONS);
    if (!gpu_extension(extensions, "EGL_EXT_image_dma_buf_import") ||
        !gpu_extension(extensions, "EGL_KHR_surfaceless_context") ||
        !gpu_extension(extensions, "EGL_KHR_fence_sync") || !eglBindAPI(EGL_OPENGL_ES_API))
        return fail(stage, "egl-extensions", -ENOTSUP);
    const EGLint attributes[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, 0,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
    EGLConfig configuration;
    EGLint count = 0;
    if (!eglChooseConfig(backend.display, attributes, &configuration, 1, &count) || count != 1)
        return fail(stage, "egl-config", -ENOTSUP);
    const EGLint context_attributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    backend.context = eglCreateContext(backend.display, configuration, EGL_NO_CONTEXT, context_attributes);
    if (backend.context == EGL_NO_CONTEXT ||
        !eglMakeCurrent(backend.display, EGL_NO_SURFACE, EGL_NO_SURFACE, backend.context))
        return fail(stage, "egl-context", -EIO);
    const char *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    if (!gpu_renderer_supported(renderer)) {
        fprintf(stderr, "ORCA_NATIVE_GPU_REJECT renderer=%.*s\n", 95, renderer ? renderer : "unavailable");
        return fail(stage, "hardware-renderer", -ENODEV);
    }
    std::snprintf(backend.renderer, sizeof(backend.renderer), "%s", renderer);
    if (!gpu_extension(reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS)), "GL_OES_EGL_image"))
        return fail(stage, "gl-image-extension", -ENOTSUP);
    backend.create_image = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    backend.destroy_image = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    backend.image_storage = reinterpret_cast<PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC>(
        eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES"));
    backend.create_sync = reinterpret_cast<PFNEGLCREATESYNCKHRPROC>(eglGetProcAddress("eglCreateSyncKHR"));
    backend.wait_sync = reinterpret_cast<PFNEGLCLIENTWAITSYNCKHRPROC>(eglGetProcAddress("eglClientWaitSyncKHR"));
    backend.destroy_sync = reinterpret_cast<PFNEGLDESTROYSYNCKHRPROC>(eglGetProcAddress("eglDestroySyncKHR"));
    if (!backend.create_image || !backend.destroy_image || !backend.image_storage ||
        !backend.create_sync || !backend.wait_sync || !backend.destroy_sync)
        return fail(stage, "egl-image-functions", -ENOTSUP);
    GLint maximum = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    if (maximum < int(backend.width) || maximum < int(backend.height))
        return fail(stage, "texture-dimensions", -ENOTSUP);
    return 0;
}

static GLuint compile_shader(GLenum type, const char *source) noexcept
{
    GLuint shader = glCreateShader(type);
    if (!shader)
        return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[512]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        fprintf(stderr, "ORCA_NATIVE_GPU_SHADER_ERROR message=%s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static int initialize_program(gpu_backend &backend, const char **stage) noexcept
{
    GLuint vertex = compile_shader(GL_VERTEX_SHADER, gpu_vertex_shader);
    GLuint fragment = compile_shader(GL_FRAGMENT_SHADER, gpu_fragment_shader);
    if (!vertex || !fragment) {
        if (vertex)
            glDeleteShader(vertex);
        if (fragment)
            glDeleteShader(fragment);
        return fail(stage, "shader-compile", -EIO);
    }
    backend.program = glCreateProgram();
    glAttachShader(backend.program, vertex);
    glAttachShader(backend.program, fragment);
    glBindAttribLocation(backend.program, 0, "position");
    glBindAttribLocation(backend.program, 1, "uv");
    glLinkProgram(backend.program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = 0;
    glGetProgramiv(backend.program, GL_LINK_STATUS, &linked);
    if (!linked)
        return fail(stage, "shader-link", -EIO);
    glUseProgram(backend.program);
    glUniform1i(glGetUniformLocation(backend.program, "surface"), 0);
    glGenBuffers(1, &backend.vertices);
    glBindBuffer(GL_ARRAY_BUFFER, backend.vertices);
    glBufferData(GL_ARRAY_BUFFER, sizeof(gpu_vertices), gpu_vertices, GL_STATIC_DRAW);
    glGenTextures(1, &backend.texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, backend.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, backend.width, backend.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return glGetError() == GL_NO_ERROR ? 0 : fail(stage, "texture-storage", -EIO);
}

static int allocate_scanout(gpu_backend &backend, gpu_buffer &buffer, const char **stage) noexcept
{
    drm_mode_create_dumb allocation{};
    allocation.width = gpu_allocation_width(backend.width);
    allocation.height = backend.height;
    allocation.bpp = 32;
    if (drmIoctl(backend.kms.get(), DRM_IOCTL_MODE_CREATE_DUMB, &allocation) != 0)
        return fail(stage, "scanout-allocation", -errno);
    buffer.handle = allocation.handle;
    if (!gpu_scanout_layout(backend.width, backend.height, allocation.pitch, allocation.size))
        return fail(stage, "scanout-layout", -ENOTSUP);
    uint32_t handles[4] = { buffer.handle, 0, 0, 0 }, pitches[4] = { allocation.pitch, 0, 0, 0 };
    uint32_t offsets[4]{};
    if (drmModeAddFB2(backend.kms.get(), backend.width, backend.height, DRM_FORMAT_XRGB8888,
                      handles, pitches, offsets, &buffer.framebuffer, 0) != 0)
        return fail(stage, "scanout-framebuffer", -errno);
    int exported = -1;
    if (drmPrimeHandleToFD(backend.kms.get(), buffer.handle, DRM_CLOEXEC | DRM_RDWR, &exported) != 0)
        return fail(stage, "scanout-export", -errno);
    unique_fd dma_buf(exported);
    const EGLint attributes[] = { EGL_WIDTH, EGLint(backend.width), EGL_HEIGHT, EGLint(backend.height),
        EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_XRGB8888, EGL_DMA_BUF_PLANE0_FD_EXT, exported,
        EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0, EGL_DMA_BUF_PLANE0_PITCH_EXT, EGLint(allocation.pitch), EGL_NONE };
    EGLImageKHR image = backend.create_image(backend.display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT,
                                             nullptr, attributes);
    if (image == EGL_NO_IMAGE_KHR)
        return fail(stage, "scanout-import", -EIO);
    glGenRenderbuffers(1, &buffer.storage);
    glBindRenderbuffer(GL_RENDERBUFFER, buffer.storage);
    backend.image_storage(GL_RENDERBUFFER, image);
    backend.destroy_image(backend.display, image);
    glGenFramebuffers(1, &buffer.target);
    glBindFramebuffer(GL_FRAMEBUFFER, buffer.target);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, buffer.storage);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!complete || glGetError() != GL_NO_ERROR)
        return fail(stage, "scanout-render-target", -EIO);
    return 0;
}

gpu_backend *gpu_open(uint32_t width, uint32_t height, const char *render_node,
                      const char *kms_card, const char **stage, int *error) noexcept
{
    *stage = "geometry";
    *error = -EINVAL;
    if (!gpu_geometry(width, height))
        return nullptr;
    std::unique_ptr<gpu_backend> backend(new (std::nothrow) gpu_backend);
    if (!backend) {
        *stage = "allocation";
        *error = -ENOMEM;
        return nullptr;
    }
    backend->width = width;
    backend->height = height;
    *stage = "render-node";
    *error = open_node(backend->render, render_node, true, "msm");
    if (*error != 0)
        return nullptr;
    *stage = "kms-card";
    *error = open_node(backend->kms, kms_card, false, "simpledrm");
    if (*error != 0)
        return nullptr;
    *error = discover_display(*backend, stage);
    if (*error == 0)
        *error = initialize_egl(*backend, stage);
    if (*error == 0)
        *error = initialize_program(*backend, stage);
    for (auto &buffer : backend->buffers) {
        if (*error != 0)
            break;
        *error = allocate_scanout(*backend, buffer, stage);
    }
    if (*error != 0)
        return nullptr;
    *stage = "ready";
    return backend.release();
}

static int wait_flip(gpu_backend &backend, uint64_t serial) noexcept
{
    const int64_t deadline = milliseconds() + 1000;
    std::array<uint8_t, 4096> events;
    for (;;) {
        const int64_t remaining = deadline - milliseconds();
        if (remaining <= 0)
            return -ETIMEDOUT;
        pollfd pending{backend.kms.get(), POLLIN, 0};
        const int result = poll(&pending, 1, int(remaining));
        if (result < 0 && errno == EINTR)
            continue;
        if (result <= 0 || !(pending.revents & POLLIN))
            return result == 0 ? -ETIMEDOUT : -EIO;
        const ssize_t count = read(backend.kms.get(), events.data(), events.size());
        if (count < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (count <= 0)
            return -EIO;
        size_t offset = 0;
        while (offset + sizeof(drm_event) <= size_t(count)) {
            drm_event event;
            std::memcpy(&event, events.data() + offset, sizeof(event));
            if (event.length < sizeof(event) || event.length > size_t(count) - offset)
                return -EPROTO;
            if (event.type == DRM_EVENT_FLIP_COMPLETE) {
                if (event.length != sizeof(drm_event_vblank))
                    return -EPROTO;
                drm_event_vblank completed;
                std::memcpy(&completed, events.data() + offset, sizeof(completed));
                if (completed.user_data == serial && completed.crtc_id == backend.crtc)
                    return 0;
            }
            offset += event.length;
        }
        if (offset != size_t(count))
            return -EPROTO;
    }
}

int gpu_present(gpu_backend *backend, const uint8_t *rgba, const char **stage) noexcept
{
    if (!backend)
        return fail(stage, "backend", -EINVAL);
    if (!eglMakeCurrent(backend->display, EGL_NO_SURFACE, EGL_NO_SURFACE, backend->context))
        return fail(stage, "egl-current", -EIO);
    gpu_buffer &buffer = backend->buffers[backend->next];
    glBindFramebuffer(GL_FRAMEBUFFER, buffer.target);
    glViewport(0, 0, backend->width, backend->height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_DITHER);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (rgba) {
        glUseProgram(backend->program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, backend->texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, backend->width, backend->height,
                        GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        glBindBuffer(GL_ARRAY_BUFFER, backend->vertices);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                              reinterpret_cast<void *>(2 * sizeof(float)));
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisable(GL_BLEND);
    }
    if (glGetError() != GL_NO_ERROR)
        return fail(stage, "gles-compose", -EIO);
    /* simpledrm copies shared memory on the CPU after the GPU has completed.
     * Bound the completion wait so a stalled submission can select CPU fallback.
     */
    if (!backend->create_sync || !backend->wait_sync || !backend->destroy_sync)
        return fail(stage, "gpu-sync-functions", -ENOTSUP);
    EGLSyncKHR sync = backend->create_sync(backend->display, EGL_SYNC_FENCE_KHR, nullptr);
    if (sync == EGL_NO_SYNC_KHR)
        return fail(stage, "gpu-sync-create", -EIO);
    const EGLint completed = backend->wait_sync(backend->display, sync, EGL_SYNC_FLUSH_COMMANDS_BIT_KHR,
                                               1000000000ULL);
    const bool destroyed = backend->destroy_sync(backend->display, sync);
    if (completed != EGL_CONDITION_SATISFIED_KHR || !destroyed)
        return fail(stage, "gpu-completion", completed == EGL_TIMEOUT_EXPIRED_KHR ? -ETIMEDOUT : -EIO);
    if (++backend->sequence == 0)
        ++backend->sequence;
    const uint64_t serial = backend->sequence;
    if (drmModePageFlip(backend->kms.get(), backend->crtc, buffer.framebuffer,
                        DRM_MODE_PAGE_FLIP_EVENT, reinterpret_cast<void *>(uintptr_t(serial))) != 0)
        return fail(stage, "page-flip", -errno);
    backend->presented = true;
    const int result = wait_flip(*backend, serial);
    if (result != 0)
        return fail(stage, "page-flip-completion", result);
    backend->next ^= 1;
    *stage = "presented";
    return 0;
}

const char *gpu_renderer(const gpu_backend *backend) noexcept
{
    return backend ? backend->renderer : "unavailable";
}

int gpu_backend::restore() noexcept
{
    if (!presented || restored)
        return 0;
    if (drmModeSetCrtc(kms.get(), crtc, saved_framebuffer, 0, 0, connectors.data(),
                       connector_count, &mode) != 0)
        return -errno;
    restored = true;
    return 0;
}

gpu_backend::~gpu_backend()
{
    const int restoration = restore();
    if (restoration != 0)
        fprintf(stderr, "ORCA_NATIVE_GPU_RESTORE_FAILED errno=%d\n", -restoration);
    bool current = context != EGL_NO_CONTEXT && initialized &&
                   eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
    if (current) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        for (auto &buffer : buffers) {
            if (buffer.target)
                glDeleteFramebuffers(1, &buffer.target);
            if (buffer.storage)
                glDeleteRenderbuffers(1, &buffer.storage);
        }
        if (texture)
            glDeleteTextures(1, &texture);
        if (vertices)
            glDeleteBuffers(1, &vertices);
        if (program)
            glDeleteProgram(program);
    }
    if (initialized) {
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT)
            eglDestroyContext(display, context);
        eglTerminate(display);
    }
    if (device)
        gbm_device_destroy(device);
    for (auto &buffer : buffers) {
        if (buffer.framebuffer)
            drmModeRmFB(kms.get(), buffer.framebuffer);
        if (buffer.handle) {
            drm_mode_destroy_dumb destroy{};
            destroy.handle = buffer.handle;
            drmIoctl(kms.get(), DRM_IOCTL_MODE_DESTROY_DUMB, &destroy);
        }
    }
}

int gpu_close(gpu_backend *backend) noexcept
{
    if (!backend)
        return 0;
    int result = backend->restore();
    delete backend;
    return result;
}

} // namespace orca
