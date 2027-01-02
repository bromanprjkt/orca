#ifndef ORCA_NATIVE_GPU_POLICY_HPP
#define ORCA_NATIVE_GPU_POLICY_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace orca {

inline bool gpu_renderer_supported(const char *name) noexcept
{
    return name && (!std::strcmp(name, "FD610") || !std::strcmp(name, "Adreno 610") ||
                    !std::strcmp(name, "Adreno (TM) 610"));
}

inline bool gpu_extension(const char *extensions, const char *wanted) noexcept
{
    if (!extensions || !wanted || !*wanted || std::strchr(wanted, ' '))
        return false;
    const size_t length = std::strlen(wanted);
    for (const char *next = extensions; (next = std::strstr(next, wanted)); next += length)
        if ((next == extensions || next[-1] == ' ') && (next[length] == ' ' || !next[length]))
            return true;
    return false;
}

inline bool gpu_node_path(const char *path, bool render, unsigned int &minor) noexcept
{
    const char *prefix = render ? "/dev/dri/renderD" : "/dev/dri/card";
    const size_t length = std::strlen(prefix);
    if (!path || std::strncmp(path, prefix, length))
        return false;
    const char *number = path + length;
    if (!*number || (number[0] == '0' && number[1]))
        return false;
    unsigned int value = 0;
    for (; *number; ++number) {
        if (*number < '0' || *number > '9' || value > 255)
            return false;
        value = value * 10 + static_cast<unsigned int>(*number - '0');
    }
    if ((render && (value < 128 || value > 255)) || (!render && value > 63))
        return false;
    minor = value;
    return true;
}

inline bool gpu_geometry(uint32_t width, uint32_t height) noexcept
{
    return width && height && width <= 4096 && height <= 4096 &&
           uint64_t(width) * height * 4 <= 16u * 1024u * 1024u;
}

inline uint32_t gpu_allocation_width(uint32_t width) noexcept
{
    return ((width * 4 + 63) & ~uint32_t(63)) / 4;
}

inline bool gpu_scanout_layout(uint32_t width, uint32_t height, uint32_t pitch, uint64_t size) noexcept
{
    return gpu_geometry(width, height) && pitch >= width * 4 && pitch % 64 == 0 &&
           pitch <= uint32_t(std::numeric_limits<int32_t>::max()) &&
           uint64_t(pitch) * height <= size && size <= 64u * 1024u * 1024u;
}

} // namespace orca

#endif
