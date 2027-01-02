#define ORCA_HAVE_GPU 1
#include "../../graphics/native/gpu.cpp"

#include <cassert>
#include <vector>

/* This isolated software EGL fixture checks production shaders and upload
 * orientation. It never opens a DRM node or claims physical GPU coverage. */
int main()
{
    const char *rejected_stage = nullptr;
    int rejected_error = 0;
    assert(!orca::gpu_open(0, 2400, "/dev/null", "/dev/null", &rejected_stage, &rejected_error));
    assert(rejected_error == -EINVAL && !std::strcmp(rejected_stage, "geometry"));
    assert(!orca::gpu_open(1080, 2400, "/dev/null", "/dev/null", &rejected_stage, &rejected_error));
    assert(rejected_error == -EINVAL && !std::strcmp(rejected_stage, "render-node"));
    {
        /* Exercise the production DRM event decoder using an ordinary pipe. */
        int channels[2];
        assert(pipe2(channels, O_CLOEXEC | O_NONBLOCK) == 0);
        orca::gpu_backend events;
        events.kms.reset(channels[0]);
        orca::unique_fd writer(channels[1]);
        events.crtc = 42;
        drm_event_vblank completed{};
        completed.base.type = DRM_EVENT_FLIP_COMPLETE;
        completed.base.length = sizeof(completed);
        completed.user_data = 7;
        completed.crtc_id = events.crtc;
        assert(write(writer.get(), &completed, sizeof(completed)) == ssize_t(sizeof(completed)));
        assert(orca::wait_flip(events, 7) == 0);
        completed.user_data = 6;
        assert(write(writer.get(), &completed, sizeof(completed)) == ssize_t(sizeof(completed)));
        completed.user_data = 7;
        assert(write(writer.get(), &completed, sizeof(completed)) == ssize_t(sizeof(completed)));
        assert(orca::wait_flip(events, 7) == 0);
        completed.base.length = 1;
        assert(write(writer.get(), &completed, sizeof(completed)) == ssize_t(sizeof(completed)));
        assert(orca::wait_flip(events, 7) == -EPROTO);
        assert(orca::wait_flip(events, 7) == -ETIMEDOUT);
        writer.reset();
        assert(orca::wait_flip(events, 7) == -EIO);
    }
    auto platform = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    assert(platform);
    orca::gpu_backend backend;
    backend.width = backend.height = 2;
    backend.display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major, minor;
    assert(backend.display != EGL_NO_DISPLAY && eglInitialize(backend.display, &major, &minor));
    backend.initialized = true;
    assert(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint attributes[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    EGLConfig configuration;
    EGLint count;
    assert(eglChooseConfig(backend.display, attributes, &configuration, 1, &count) && count == 1);
    const EGLint context_attributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    backend.context = eglCreateContext(backend.display, configuration, EGL_NO_CONTEXT, context_attributes);
    assert(backend.context != EGL_NO_CONTEXT);
    assert(eglMakeCurrent(backend.display, EGL_NO_SURFACE, EGL_NO_SURFACE, backend.context));
    backend.create_sync = reinterpret_cast<PFNEGLCREATESYNCKHRPROC>(eglGetProcAddress("eglCreateSyncKHR"));
    backend.wait_sync = reinterpret_cast<PFNEGLCLIENTWAITSYNCKHRPROC>(eglGetProcAddress("eglClientWaitSyncKHR"));
    backend.destroy_sync = reinterpret_cast<PFNEGLDESTROYSYNCKHRPROC>(eglGetProcAddress("eglDestroySyncKHR"));
    assert(backend.create_sync && backend.wait_sync && backend.destroy_sync);
    const char *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    assert(renderer && !orca::gpu_renderer_supported(renderer));
    const char *stage;
    assert(orca::initialize_program(backend, &stage) == 0);
    GLuint output;
    glGenTextures(1, &output);
    glBindTexture(GL_TEXTURE_2D, output);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &backend.buffers[0].target);
    glBindFramebuffer(GL_FRAMEBUFFER, backend.buffers[0].target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    const uint8_t input[] = { 64, 16, 8, 128, 0, 255, 0, 255,
                              0, 0, 255, 255, 0, 0, 0, 0 };
    assert(orca::gpu_present(&backend, input, &stage) < 0 && !std::strcmp(stage, "page-flip"));
    uint8_t pixels[16]{};
    glReadPixels(0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    assert(glGetError() == GL_NO_ERROR);
    for (size_t index = 0; index < sizeof(input); index += 4) {
        assert(!std::memcmp(pixels + index, input + index, 3));
        assert(pixels[index + 3] == 255);
    }
    assert(orca::gpu_present(&backend, nullptr, &stage) < 0 && !std::strcmp(stage, "page-flip"));
    glReadPixels(0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    for (size_t index = 0; index < sizeof(pixels); index += 4)
        assert(pixels[index] == 0 && pixels[index + 1] == 0 && pixels[index + 2] == 0 && pixels[index + 3] == 255);
    /* More than 2,048 rows catches insufficient fragment UV precision. */
    backend.width = 2;
    backend.height = 2400;
    glBindTexture(GL_TEXTURE_2D, backend.texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, backend.width, backend.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindTexture(GL_TEXTURE_2D, output);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, backend.width, backend.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    std::vector<uint8_t> tall(size_t(backend.width) * backend.height * 4);
    std::vector<uint8_t> tall_pixels(tall.size());
    for (uint32_t row = 0; row < backend.height; ++row) {
        for (uint32_t column = 0; column < backend.width; ++column) {
            const size_t offset = (size_t(row) * backend.width + column) * 4;
            tall[offset] = uint8_t(row % 251);
            tall[offset + 1] = uint8_t(row / 251);
            tall[offset + 2] = uint8_t(column * 255);
            tall[offset + 3] = 255;
        }
    }
    assert(orca::gpu_present(&backend, tall.data(), &stage) < 0 && !std::strcmp(stage, "page-flip"));
    glReadPixels(0, 0, backend.width, backend.height, GL_RGBA, GL_UNSIGNED_BYTE, tall_pixels.data());
    assert(glGetError() == GL_NO_ERROR && tall == tall_pixels);
    auto wait_sync = backend.wait_sync;
    backend.wait_sync = +[](EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR) -> EGLint {
        return EGL_TIMEOUT_EXPIRED_KHR;
    };
    assert(orca::gpu_present(&backend, nullptr, &stage) == -ETIMEDOUT);
    assert(!std::strcmp(stage, "gpu-completion"));
    backend.wait_sync = wait_sync;
    glDeleteTextures(1, &output);
    std::printf("ORCA GPU shader fixture passed renderer=%s hardware=not-tested\n", renderer);
}
