#define ORCA_HAVE_GPU 1
#define main orca_test_compositor_main
#include "../../graphics/native/compositor.cpp"
#undef main

#include <cassert>
#include <cstring>

namespace orca {
struct gpu_backend {};
static int presentations, closed;
static int close_result;
static int present_result = -EIO;
static bool saw_black;
static int opened;
gpu_backend *gpu_open(uint32_t, uint32_t, const char *, const char *, const char **stage, int *error) noexcept
{
    ++opened;
    *stage = "fixture-unavailable";
    *error = -ENODEV;
    return nullptr;
}
int gpu_present(gpu_backend *, const uint8_t *rgba, const char **stage) noexcept
{
    ++presentations;
    saw_black = !rgba;
    *stage = "fixture-submit-failed";
    return present_result;
}
const char *gpu_renderer(const gpu_backend *) noexcept { return "fixture"; }
int gpu_close(gpu_backend *backend) noexcept
{
    if (backend)
        ++closed;
    delete backend;
    return close_result;
}
}

int main()
{
    compositor server;
    server.width = server.height = 1;
    server.bytes = 4;
    server.canvas_storage = orca::allocate_bytes(4);
    server.canvas.pixels = server.canvas_storage.get();
    assert(orca_graphics_surface_init(&server.canvas, server.canvas.pixels, 4, 1, 1, 4) == 0);
    server.clients[0].frame = orca::allocate_bytes(4);
    const uint8_t pixel[] = { 60, 30, 15, 128 };
    std::memcpy(server.clients[0].frame.get(), pixel, 4);
    server.clients[0].presented = 1;
    server.active = server.shell = 0;
    char path[] = "/tmp/orca-gpu-fallback-XXXXXX";
    server.output.file = mkstemp(path);
    assert(server.output.file >= 0 && unlink(path) == 0);
    server.output.width = server.output.height = 1;
    assert(ftruncate(server.output.file, 4) == 0);
    assert(setenv("ORCA_GPU_RENDER_NODE", "/dev/dri/renderD128", 1) == 0);
    assert(setenv("ORCA_GPU_KMS_CARD", "/dev/dri/card0", 1) == 0);
    initialize_gpu(&server, 0);
    assert(!server.gpu && orca::opened == 0);
    initialize_gpu(&server, 1);
    assert(!server.gpu && orca::opened == 1);
    assert(render(&server) == 0);
    uint8_t presented[4];
    assert(pread(server.output.file, presented, 4, 0) == 4);
    assert(!std::memcmp(presented, pixel, 3) && presented[3] == 255);
    server.gpu = new orca::gpu_backend;
    assert(render(&server) == 0);
    assert(!server.gpu && orca::presentations == 1 && orca::closed == 1 && !orca::saw_black);
    assert(!std::memcmp(server.canvas.pixels, pixel, 3) && server.canvas.pixels[3] == 255);
    assert(pread(server.output.file, presented, 4, 0) == 4 && !std::memcmp(presented, server.canvas.pixels, 4));
    assert(render(&server) == 0 && orca::presentations == 1);
    server.gpu = new orca::gpu_backend;
    server.shell = -1;
    assert(render(&server) == 0 && orca::saw_black);
    assert(server.canvas.pixels[0] == 0 && server.canvas.pixels[3] == 255);
    server.gpu = new orca::gpu_backend;
    server.shell = server.active;
    orca::present_result = -ETIMEDOUT;
    assert(render(&server) == 0 && !server.gpu && orca::presentations == 3);
    assert(pread(server.output.file, presented, 4, 0) == 4);
    assert(!std::memcmp(presented, pixel, 3) && presented[3] == 255);
    server.gpu = new orca::gpu_backend;
    orca::close_result = -EBUSY;
    const uint8_t unchanged[] = { 0x12, 0x34, 0x56, 0x78 };
    assert(pwrite(server.output.file, unchanged, 4, 0) == 4);
    assert(render(&server) == -EBUSY && !server.gpu);
    assert(pread(server.output.file, presented, 4, 0) == 4 && !std::memcmp(presented, unchanged, 4));
    assert(orca::presentations == 4 && orca::closed == 4);
    std::puts("ORCA automatic GPU-to-CPU fallback passed");
}
