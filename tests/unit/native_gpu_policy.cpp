#include "../../graphics/native/gpu_policy.hpp"

#include <cassert>
#include <climits>
#include <initializer_list>

int main()
{
    for (const char *name : { "FD610", "Adreno 610", "Adreno (TM) 610" })
        assert(orca::gpu_renderer_supported(name));
    for (const char *name : { "llvmpipe (LLVM 20)", "softpipe", "swrast", "FD610 software",
                             "virgl", "Adreno 615", "", "AMD Radeon" })
        assert(!orca::gpu_renderer_supported(name));
    assert(!orca::gpu_renderer_supported(nullptr));
    unsigned int minor = UINT_MAX;
    assert(orca::gpu_node_path("/dev/dri/renderD128", true, minor) && minor == 128);
    assert(orca::gpu_node_path("/dev/dri/renderD255", true, minor) && minor == 255);
    assert(orca::gpu_node_path("/dev/dri/card0", false, minor) && minor == 0);
    assert(orca::gpu_node_path("/dev/dri/card63", false, minor) && minor == 63);
    for (const char *path : { "/dev/dri/renderD127", "/dev/dri/renderD256", "/dev/dri/renderD0128",
                             "/dev/dri/renderD128/child", "/dev/dri/../renderD128", "/dev/dri/card0",
                             "/dev/dri/renderD", "/dev/dri/renderD-1", "/dev/dri/renderD999999999999999" })
        assert(!orca::gpu_node_path(path, true, minor));
    for (const char *path : { "/dev/dri/card64", "/dev/dri/card00", "/dev/dri/card0x", "card0" })
        assert(!orca::gpu_node_path(path, false, minor));
    assert(!orca::gpu_node_path(nullptr, true, minor));
    assert(orca::gpu_geometry(1080, 2400));
    assert(orca::gpu_geometry(4096, 1024));
    assert(!orca::gpu_geometry(0, 1) && !orca::gpu_geometry(4096, 4096));
    assert(!orca::gpu_geometry(UINT32_MAX, UINT32_MAX));
    assert(orca::gpu_allocation_width(1080) == 1088);
    assert(orca::gpu_scanout_layout(1080, 2400, 4352, 4352u * 2400));
    assert(!orca::gpu_scanout_layout(1080, 2400, 4320, 4320u * 2400));
    assert(!orca::gpu_scanout_layout(1080, 2400, 4352, 4352u * 2400 - 1));
    assert(!orca::gpu_scanout_layout(1080, 2400, UINT32_MAX, UINT64_MAX));
    assert(orca::gpu_extension("EGL_A EGL_B EGL_C", "EGL_B"));
    assert(orca::gpu_extension("EGL_B", "EGL_B"));
    assert(!orca::gpu_extension("EGL_B_extra", "EGL_B"));
    assert(!orca::gpu_extension("OTHER_EGL_B", "EGL_B"));
    assert(!orca::gpu_extension(nullptr, "EGL_B"));
    assert(!orca::gpu_extension("EGL_B", "") && !orca::gpu_extension("EGL_B", "EGL B"));
}
