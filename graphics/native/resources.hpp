#ifndef ORCA_NATIVE_RESOURCES_HPP
#define ORCA_NATIVE_RESOURCES_HPP

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>
#include <utility>

namespace orca {

class unique_fd {
public:
    unique_fd() noexcept = default;
    explicit unique_fd(int descriptor) noexcept : descriptor_(descriptor) {}
    ~unique_fd() { reset(); }
    unique_fd(const unique_fd &) = delete;
    unique_fd &operator=(const unique_fd &) = delete;
    unique_fd(unique_fd &&other) noexcept : descriptor_(other.release()) {}
    unique_fd &operator=(unique_fd &&other) noexcept
    {
        if (this != &other)
            reset(other.release());
        return *this;
    }
    int get() const noexcept { return descriptor_; }
    int release() noexcept { return std::exchange(descriptor_, -1); }
    void reset(int descriptor = -1) noexcept
    {
        if (descriptor_ >= 0)
            close(descriptor_);
        descriptor_ = descriptor;
    }

private:
    int descriptor_ = -1;
};

class mapped_region {
public:
    mapped_region() noexcept = default;
    mapped_region(void *address, size_t size) noexcept : address_(address), size_(size) {}
    ~mapped_region() { reset(); }
    mapped_region(const mapped_region &) = delete;
    mapped_region &operator=(const mapped_region &) = delete;
    mapped_region(mapped_region &&other) noexcept
        : address_(std::exchange(other.address_, MAP_FAILED)), size_(std::exchange(other.size_, 0)) {}
    mapped_region &operator=(mapped_region &&other) noexcept
    {
        if (this != &other) {
            reset();
            address_ = std::exchange(other.address_, MAP_FAILED);
            size_ = std::exchange(other.size_, 0);
        }
        return *this;
    }
    bool valid() const noexcept { return address_ != MAP_FAILED; }
    uint8_t *data() const noexcept { return static_cast<uint8_t *>(address_); }
    uint8_t *release() noexcept
    {
        size_ = 0;
        return static_cast<uint8_t *>(std::exchange(address_, MAP_FAILED));
    }
    void reset() noexcept
    {
        if (valid())
            munmap(address_, size_);
        address_ = MAP_FAILED;
        size_ = 0;
    }

private:
    void *address_ = MAP_FAILED;
    size_t size_ = 0;
};

struct free_bytes {
    void operator()(uint8_t *bytes) const noexcept { std::free(bytes); }
};

using byte_buffer = std::unique_ptr<uint8_t[], free_bytes>;

inline byte_buffer allocate_bytes(size_t size) noexcept
{
    return byte_buffer(static_cast<uint8_t *>(std::calloc(1, size)));
}

} // namespace orca

#endif
