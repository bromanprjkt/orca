#ifndef ORCA_NATIVE_GPU_HPP
#define ORCA_NATIVE_GPU_HPP

#include <cstdint>
#include <cerrno>

namespace orca {

struct gpu_backend;

#ifdef ORCA_HAVE_GPU
gpu_backend *gpu_open(uint32_t width, uint32_t height, const char *render_node,
                      const char *kms_card, const char **stage, int *error) noexcept;
int gpu_present(gpu_backend *backend, const uint8_t *rgba, const char **stage) noexcept;
const char *gpu_renderer(const gpu_backend *backend) noexcept;
int gpu_close(gpu_backend *backend) noexcept;
#else
inline gpu_backend *gpu_open(uint32_t, uint32_t, const char *, const char *,
                             const char **stage, int *error) noexcept
{
    *stage = "not-built";
    *error = -ENOTSUP;
    return nullptr;
}
inline int gpu_present(gpu_backend *, const uint8_t *, const char **stage) noexcept
{
    *stage = "not-built";
    return -ENOTSUP;
}
inline const char *gpu_renderer(const gpu_backend *) noexcept { return "unavailable"; }
inline int gpu_close(gpu_backend *) noexcept { return 0; }
#endif

} // namespace orca

#endif
