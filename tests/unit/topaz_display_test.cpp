// Exercise the production presenter with mocked DRM, EGL and GLES boundaries.
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include <poll.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

struct Failure { std::string stage; };
static std::string failure;
static unsigned allocations, imports, closes, flips, finishes, completions, samples;
static std::vector<unsigned> pitches;
static bool shortAllocation, unalignedPitch, narrowPitch, paddedPitch, oversizedPitch, failImport;
static bool failFlip, failCompletion;

extern "C" {
int open(const char *, int, ...) { return 9; }
int close(int fd) { assert(fd == 10); ++closes; return 0; }
int ioctl(int fd, unsigned long op, ...) {
    assert(fd == 9);
    va_list args; va_start(args, op); void *arg = va_arg(args, void *); va_end(args);
    switch (op) {
    case DRM_IOCTL_MODE_GETRESOURCES: {
        auto *r = static_cast<drm_mode_card_res *>(arg);
        assert(r->count_crtcs == 1);
        *reinterpret_cast<uint32_t *>(r->crtc_id_ptr) = 1; break;
    }
    case DRM_IOCTL_MODE_GETCRTC: {
        auto *r = static_cast<drm_mode_crtc *>(arg);
        r->mode_valid = 1; r->mode.hdisplay = 1080; r->mode.vdisplay = 2400; break;
    }
    case DRM_IOCTL_MODE_CREATE_DUMB: {
        auto *r = static_cast<drm_mode_create_dumb *>(arg);
        assert(r->height == 2400 && r->bpp == 32);
        r->handle = ++allocations;
        r->pitch = unalignedPitch ? 4320 : narrowPitch ? 4288 : r->width * 4 + (paddedPitch ? 64 : 0);
        if (oversizedPitch) r->pitch = 0x80000000u;
        r->size = uint64_t(r->pitch) * r->height - (shortAllocation ? 1 : 0);
        pitches.push_back(r->pitch); break;
    }
    case DRM_IOCTL_MODE_ADDFB2: {
        auto *r = static_cast<drm_mode_fb_cmd2 *>(arg);
        assert(r->width == 1080 && r->height == 2400 && r->pixel_format == DRM_FORMAT_XRGB8888);
        r->fb_id = allocations; break;
    }
    case DRM_IOCTL_PRIME_HANDLE_TO_FD:
        static_cast<drm_prime_handle *>(arg)->fd = 10; break;
    case DRM_IOCTL_MODE_PAGE_FLIP: {
        auto *r = static_cast<drm_mode_crtc_page_flip *>(arg);
        assert(r->crtc_id == 1 && r->fb_id == flips % 2 + 1 && r->flags == DRM_MODE_PAGE_FLIP_EVENT);
        ++flips;
        assert(finishes == flips && completions == flips - 1);
        if (failFlip && flips == 3) { errno = EIO; return -1; }
        break;
    }
    default: assert(false);
    }
    return 0;
}
int poll(pollfd *fds, nfds_t count, int timeout) {
    assert(count == 1 && timeout == 500); fds[0].revents = POLLIN; return 1;
}
ssize_t read(int fd, void *out, size_t bytes) {
    assert(fd == 9 && bytes == sizeof(drm_event_vblank));
    ++completions;
    auto *event = static_cast<drm_event_vblank *>(out);
    event->base.type = failCompletion && flips == 3 ? 0 : DRM_EVENT_FLIP_COMPLETE;
    return bytes;
}
unsigned alarm(unsigned value) { assert(value == 0); return 0; }
const GLubyte *glGetString(GLenum name) {
    assert(name == GL_RENDERER); return reinterpret_cast<const GLubyte *>("FD610");
}
EGLDisplay eglGetCurrentDisplay() { return reinterpret_cast<EGLDisplay>(1); }
EGLSurface eglGetCurrentSurface(EGLint which) {
    assert(which == EGL_DRAW); return reinterpret_cast<EGLSurface>(2);
}
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint attr, EGLint *out) {
    *out = attr == EGL_WIDTH ? 1080 : 2400; return EGL_TRUE;
}
EGLint eglGetError() { return EGL_BAD_ALLOC; }
static EGLImageKHR createImage(EGLDisplay, EGLContext context, EGLenum target,
                               EGLClientBuffer buffer, const EGLint *attrs) {
    assert(context == EGL_NO_CONTEXT && target == EGL_LINUX_DMA_BUF_EXT && !buffer);
    unsigned width = 0, height = 0, stride = 0;
    for (; *attrs != EGL_NONE; attrs += 2) {
        if (attrs[0] == EGL_WIDTH) width = attrs[1];
        if (attrs[0] == EGL_HEIGHT) height = attrs[1];
        if (attrs[0] == EGL_DMA_BUF_PLANE0_PITCH_EXT) stride = attrs[1];
    }
    assert(width == 1080 && height == 2400);
    // Mesa 26.3.2 fdl6_layout_image rejects an explicit linear RGBA pitch
    // that is not aligned to 64 bytes. No actual device import occurs here.
    ++imports;
    return !failImport && stride % 64 == 0 ? reinterpret_cast<EGLImageKHR>(3) : EGL_NO_IMAGE_KHR;
}
static EGLBoolean destroyImage(EGLDisplay, EGLImageKHR) { return EGL_TRUE; }
static void bindImage(GLenum target, GLeglImageOES) { assert(target == GL_RENDERBUFFER); }
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
    if (!strcmp(name, "eglCreateImageKHR")) return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(createImage);
    if (!strcmp(name, "eglDestroyImageKHR")) return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(destroyImage);
    if (!strcmp(name, "glEGLImageTargetRenderbufferStorageOES")) return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(bindImage);
    return nullptr;
}
void glGenRenderbuffers(GLsizei, GLuint *value) { *value = 1; }
void glBindRenderbuffer(GLenum, GLuint) {}
void glGenFramebuffers(GLsizei, GLuint *value) { *value = 1; }
void glBindFramebuffer(GLenum, GLuint) {}
void glFramebufferRenderbuffer(GLenum, GLenum, GLenum, GLuint) {}
GLenum glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
void glDeleteRenderbuffers(GLsizei, const GLuint *) {}
void glDisable(GLenum) {}
void glBlitFramebuffer(GLint x0, GLint y0, GLint x1, GLint y1,
                       GLint u0, GLint v0, GLint u1, GLint v1, GLbitfield bits, GLenum filter) {
    assert(x0 == 0 && y0 == 0 && x1 == 1080 && y1 == 2400);
    assert(u0 == 0 && v0 == 2400 && u1 == 1080 && v1 == 0);
    assert(bits == GL_COLOR_BUFFER_BIT && filter == GL_NEAREST);
}
void glFinish() { assert(finishes == flips); ++finishes; }
GLenum glGetError() { return GL_NO_ERROR; }
}

[[noreturn]] static void testExit(int code) { assert(code == 70); throw Failure{failure}; }
#define _exit testExit
#include "TopazDisplay.h"
#undef _exit

int main(int argc, char **argv)
{
    assert(argc == 2);
    std::string scenario = argv[1];
    shortAllocation = scenario == "short";
    unalignedPitch = scenario == "unaligned";
    failImport = scenario == "import";
    narrowPitch = scenario == "narrow";
    paddedPitch = scenario == "padded";
    oversizedPitch = scenario == "oversized";
    failFlip = scenario == "flip";
    failCompletion = scenario == "completion";
    TopazDisplay display;
    QQuickWindow window;
    try {
        display.attach(&window, [](qint64 blit, qint64 gpu, qint64 kms, qint64 complete) {
            assert(blit >= 0 && gpu >= 0 && kms >= 0 && complete >= 0);
            assert(completions == flips && finishes == flips && flips == samples + 2);
            ++samples;
        });
        for (int frame = 0; frame < 3; ++frame) window.render();
    }
    catch (const Failure &e) {
        if (scenario == "good" || scenario == "padded") { fprintf(stderr, "unexpected stage %s", e.stage.c_str()); return 1; }
        if (failFlip || failCompletion) {
            assert(e.stage == (failFlip ? "page flip" : "page flip completion"));
            assert(allocations == 2 && imports == 2 && closes == 2 && flips == 3 && finishes == 3);
            assert(completions == (failFlip ? 2u : 3u) && samples == 1);
            return 0;
        }
        assert(e.stage == (failImport ? "import DMA-BUF" : "scanout layout"));
        assert(imports == (failImport ? 1u : 0u));
        assert(closes == imports && flips == 0 && samples == 0);
        return 0;
    }
    assert(scenario == "good" || scenario == "padded");
    assert(allocations == 2 && imports == 2 && closes == 2 && flips == 3 && finishes == 3);
    assert(completions == 3 && samples == 2);
    assert(pitches[0] == (paddedPitch ? 4416u : 4352u) && pitches[1] == pitches[0]);
    puts("production Adreno presenter layout, synchronization and stage sampling passed mocked boundaries");
}
