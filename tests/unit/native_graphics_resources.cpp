#include "../../graphics/native/resources.hpp"

#include <cassert>
#include <cerrno>
#include <fcntl.h>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<orca::unique_fd>);
static_assert(!std::is_copy_constructible_v<orca::mapped_region>);
static_assert(std::is_nothrow_move_constructible_v<orca::unique_fd>);
static_assert(std::is_nothrow_move_assignable_v<orca::mapped_region>);

static bool closed(int descriptor)
{
    errno = 0;
    return fcntl(descriptor, F_GETFD) == -1 && errno == EBADF;
}

int main()
{
    int first = open("/dev/null", O_RDONLY | O_CLOEXEC);
    int second = open("/dev/null", O_RDONLY | O_CLOEXEC);
    assert(first >= 0 && second >= 0);
    {
        orca::unique_fd source(first), destination(second);
        destination = std::move(source);
        assert(source.get() == -1 && destination.get() == first && closed(second));
        assert(destination.release() == first && destination.get() == -1);
    }
    assert(!closed(first));
    {
        orca::unique_fd owner(first);
        orca::unique_fd moved(std::move(owner));
        assert(owner.get() == -1 && moved.get() == first);
    }
    assert(closed(first));

    const size_t size = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    void *address = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(address != MAP_FAILED);
    {
        orca::mapped_region source(address, size), destination;
        source.data()[0] = 42;
        destination = std::move(source);
        assert(!source.valid() && destination.valid() && destination.data()[0] == 42);
        orca::mapped_region moved(std::move(destination));
        assert(!destination.valid() && moved.data() == address);
    }
    unsigned char resident;
    errno = 0;
    assert(mincore(address, size, &resident) == -1 && errno == ENOMEM);
    auto bytes = orca::allocate_bytes(64);
    assert(bytes);
    for (size_t index = 0; index < 64; ++index)
        assert(bytes[index] == 0);
}
