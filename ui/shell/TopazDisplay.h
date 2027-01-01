#pragma once

// EGLFS renders on the MSM render node. The ABL display is a separate DRM
// device, so its linear buffers are imported into GLES instead of reading
// the scene back to the CPU. Only use the mode already driving the panel.
#include <QQuickWindow>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <chrono>
#include <functional>
#include <limits>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

class TopazDisplay final
{
    static constexpr int width = 1080, height = 2400;
    // Mesa 26.3.2 fdl6_layout_image requires a 64-byte aligned explicit
    // linear pitch. simpledrm otherwise returns 4320 bytes for 1080 pixels.
    static constexpr uint32_t pitchAlignment = 64;
    static constexpr uint32_t allocationWidth = ((width * 4 + pitchAlignment - 1)
                                                  / pitchAlignment * pitchAlignment) / 4;
    struct Buffer {
        uint32_t fb = 0;
        GLuint target = 0;
    } buffers[2];
    int fd = -1, next = 0;
    uint32_t crtc = 0;

    [[noreturn]] static void fail(const char *stage, int error = 0)
    {
        qCritical("ORCA graphics: Adreno failed at %s (%d)", stage, error);
        // Exit this unprivileged session. Closing the DRM fd releases all
        // its framebuffers and handles before the launcher retries linuxfb.
        _exit(70);
    }

    template<typename T> void request(unsigned long op, T &value, const char *stage)
    {
        int result;
        do { result = ioctl(fd, op, &value); } while (result < 0 && errno == EINTR);
        if (result < 0) fail(stage, errno);
    }

    void allocate(Buffer &buffer, EGLDisplay display)
    {
        drm_mode_create_dumb bo{};
        // Pad storage only. The active mode and imported image stay 1080x2400.
        bo.width = allocationWidth;
        bo.height = height;
        bo.bpp = 32;
        request(DRM_IOCTL_MODE_CREATE_DUMB, bo, "allocate scanout");
        if (bo.pitch < width * 4 || bo.pitch % pitchAlignment != 0
            || bo.pitch > uint32_t(std::numeric_limits<EGLint>::max())
            || bo.size < uint64_t(bo.pitch) * height)
            fail("scanout layout");
        qInfo("ORCA graphics: Adreno linear scanout %dx%d, pitch %u, bytes %llu",
              width, height, bo.pitch, static_cast<unsigned long long>(bo.size));
        drm_mode_fb_cmd2 fb{};
        fb.width = width;
        fb.height = height;
        fb.pixel_format = DRM_FORMAT_XRGB8888;
        fb.handles[0] = bo.handle;
        fb.pitches[0] = bo.pitch;
        request(DRM_IOCTL_MODE_ADDFB2, fb, "register scanout");
        buffer.fb = fb.fb_id;

        drm_prime_handle prime{};
        prime.handle = bo.handle;
        prime.flags = DRM_CLOEXEC | DRM_RDWR;
        request(DRM_IOCTL_PRIME_HANDLE_TO_FD, prime, "export DMA-BUF");
        const EGLint attrs[] = {
            EGL_WIDTH, width, EGL_HEIGHT, height, EGL_LINUX_DRM_FOURCC_EXT, DRM_FORMAT_XRGB8888,
            EGL_DMA_BUF_PLANE0_FD_EXT, prime.fd, EGL_DMA_BUF_PLANE0_OFFSET_EXT, 0,
            EGL_DMA_BUF_PLANE0_PITCH_EXT, EGLint(bo.pitch), EGL_NONE
        };
        auto create = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        auto destroy = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
        auto bind = reinterpret_cast<PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC>(
            eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES"));
        if (!create || !destroy || !bind) fail("EGL image extensions");
        EGLImageKHR image = create(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attrs);
        close(prime.fd);
        if (image == EGL_NO_IMAGE_KHR) fail("import DMA-BUF", eglGetError());
        GLuint storage;
        glGenRenderbuffers(1, &storage);
        glBindRenderbuffer(GL_RENDERBUFFER, storage);
        bind(GL_RENDERBUFFER, image);
        destroy(display, image);
        glGenFramebuffers(1, &buffer.target);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, buffer.target);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, storage);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            fail("DMA-BUF render target", glGetError());
        // Delete the name only after unbinding the FBO. A delete while bound
        // would detach its color attachment under GLES.
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glDeleteRenderbuffers(1, &storage);
    }

    void initialize()
    {
        const char *name = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        const QByteArray renderer = name ? name : "";
        if (renderer != "FD610" && renderer != "Adreno 610" && renderer != "Adreno (TM) 610")
            fail("unexpected GL renderer");
        const EGLDisplay display = eglGetCurrentDisplay();
        const EGLSurface surface = eglGetCurrentSurface(EGL_DRAW);
        EGLint w = 0, h = 0;
        if (!eglQuerySurface(display, surface, EGL_WIDTH, &w) || w != width ||
            !eglQuerySurface(display, surface, EGL_HEIGHT, &h) || h != height)
            fail("EGL surface size");
        fd = open(qgetenv("ORCA_KMS_CARD").constData(), O_RDWR | O_CLOEXEC);
        if (fd < 0) fail("open simpledrm", errno);
        drm_mode_card_res res{};
        res.count_crtcs = 1;
        res.crtc_id_ptr = reinterpret_cast<uintptr_t>(&crtc);
        request(DRM_IOCTL_MODE_GETRESOURCES, res, "CRTC discovery");
        if (res.count_crtcs != 1 || !crtc) fail("CRTC count");
        drm_mode_crtc current{};
        current.crtc_id = crtc;
        request(DRM_IOCTL_MODE_GETCRTC, current, "read ABL mode");
        if (!current.mode_valid || current.mode.hdisplay != width || current.mode.vdisplay != height)
            fail("ABL mode");
        for (auto &buffer : buffers) allocate(buffer, display);
    }

public:
    using PresentationSample = std::function<void(qint64, qint64, qint64, qint64)>;

    void attach(QQuickWindow *window, const PresentationSample &sample = {})
    {
        QObject::connect(window, &QQuickWindow::afterRendering, window, [this, window, sample] {
            if (window->rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL)
                fail("Qt graphics API");
            using Clock = std::chrono::steady_clock;
            const auto start = Clock::now();
            window->beginExternalCommands();
            const bool first = fd < 0;
            if (first) initialize();
            const Buffer &buffer = buffers[next];
            glDisable(GL_SCISSOR_TEST);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, buffer.target);
            // GLES window coordinates start at the bottom, KMS starts at the top.
            glBlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            const auto submitted = Clock::now();
            // simpledrm copies from shmem. Finish GPU writes before CPU scanout.
            // This wait includes both the Qt scene and the blit.
            glFinish();
            const auto finished = Clock::now();
            if (const auto error = glGetError()) fail("GL blit", error);
            window->endExternalCommands();

            drm_mode_crtc_page_flip flip{};
            flip.crtc_id = crtc;
            flip.fb_id = buffer.fb;
            flip.flags = DRM_MODE_PAGE_FLIP_EVENT;
            const auto commitStart = Clock::now();
            request(DRM_IOCTL_MODE_PAGE_FLIP, flip, "page flip");
            const auto committed = Clock::now();
            pollfd pending{fd, POLLIN, 0};
            drm_event_vblank event{};
            if (poll(&pending, 1, 500) != 1 || !(pending.revents & POLLIN) ||
                read(fd, &event, sizeof(event)) != sizeof(event) || event.base.type != DRM_EVENT_FLIP_COMPLETE)
                fail("page flip completion");
            const auto completed = Clock::now();
            next ^= 1;
            if (first) {
                alarm(0);
                qInfo("ORCA graphics: Adreno 610 first frame presented via DMA-BUF and simpledrm");
            }
            // Allocation/import belongs to startup, so omit that first frame.
            if (sample && !first) {
                const auto ns = [](auto elapsed) {
                    return std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
                };
                sample(ns(submitted - start), ns(finished - submitted),
                       ns(committed - commitStart), ns(completed - committed));
            }
        }, Qt::DirectConnection);
        QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, window, [this] {
            if (fd >= 0) close(fd);
            fd = -1;
        }, Qt::DirectConnection);
    }
};
