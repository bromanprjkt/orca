#define main compositor_entry_for_test
#include "../../graphics/native/compositor.cpp"
#undef main

#include <assert.h>
#include <stdarg.h>

static int input_descriptor = -1, axis_queries = 0, mt_queries = 0;
static int query_failure = 0, range_mode = 0;
static std::array<unsigned char, (ABS_CNT + 7) / 8> supported_axes{};

extern "C" int __real_open(const char *, int, ...);
extern "C" int __real_fstat(int, struct stat *);
extern "C" int __real_ioctl(int, unsigned long, ...);

extern "C" int __wrap_open(const char *path, int flags, ...)
{
    if (strcmp(path, "/orca-test/evdev") == 0) {
        assert(flags == (O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
        return input_descriptor;
    }
    assert(!(flags & O_CREAT));
    return __real_open(path, flags);
}

extern "C" int __wrap_fstat(int descriptor, struct stat *status)
{
    int result = __real_fstat(descriptor, status);
    if (result == 0 && descriptor == input_descriptor)
        status->st_mode = S_IFCHR | 0600;
    return result;
}

extern "C" int __wrap_ioctl(int descriptor, unsigned long request, ...)
{
    va_list arguments;
    va_start(arguments, request);
    void *argument = va_arg(arguments, void *);
    va_end(arguments);
    if (descriptor != input_descriptor)
        return __real_ioctl(descriptor, request, argument);
    request = (uint32_t)request;
    if (request == EVIOCGVERSION) {
        *static_cast<int *>(argument) = EV_VERSION;
        return 0;
    }
    if (request == EVIOCGBIT(EV_ABS, supported_axes.size())) {
        if (query_failure == 1) { errno = EIO; return -1; }
        memcpy(argument, supported_axes.data(), supported_axes.size());
        return (int)supported_axes.size();
    }
    unsigned int code;
    if (request == EVIOCGABS(ABS_X))
        code = ABS_X;
    else if (request == EVIOCGABS(ABS_Y))
        code = ABS_Y;
    else if (request == EVIOCGABS(ABS_MT_POSITION_X))
        code = ABS_MT_POSITION_X;
    else {
        assert(request == EVIOCGABS(ABS_MT_POSITION_Y));
        code = ABS_MT_POSITION_Y;
    }
    ++axis_queries;
    if (code == ABS_MT_POSITION_X || code == ABS_MT_POSITION_Y)
        ++mt_queries;
    if (query_failure == 2) { errno = EIO; return -1; }
    auto *axis = static_cast<struct input_absinfo *>(argument);
    *axis = {};
    // Linux EVIOCGABS succeeds with zeroed metadata for an unadvertised axis
    // whenever the device has an absinfo table. Success does not imply support.
    if (supported_axes[code / 8] & (1u << (code % 8))) {
        axis->minimum = range_mode == 3 ? 100 : 0;
        axis->maximum = range_mode == 1 ? 0 : range_mode == 2 ? -1 :
                        range_mode == 3 ? 1100 : 32767;
    }
    return 0;
}

static void advertise(unsigned int code)
{
    supported_axes[code / 8] |= (unsigned char)(1u << (code % 8));
}

static void write_event(int descriptor, unsigned short type, unsigned short code, int value)
{
    struct input_event event{};
    event.type = type;
    event.code = code;
    event.value = value;
    assert(write(descriptor, &event, sizeof(event)) == (ssize_t)sizeof(event));
}

int main(void)
{
    for (int scenario = 0; scenario < 11; ++scenario) {
        int descriptors[2];
        assert(pipe2(descriptors, O_CLOEXEC | O_NONBLOCK) == 0);
        input_descriptor = descriptors[0];
        axis_queries = mt_queries = query_failure = range_mode = 0;
        supported_axes.fill(0);
        bool multitouch = scenario == 1 || scenario == 2 || scenario == 10;
        if (scenario != 3) {
            advertise(multitouch ? ABS_MT_POSITION_X : ABS_X);
            if (scenario != 8)
                advertise(multitouch ? ABS_MT_POSITION_Y : ABS_Y);
        }
        if (scenario == 2) { advertise(ABS_X); advertise(ABS_Y); }
        if (scenario == 4 || scenario == 5)
            query_failure = scenario - 3;
        if (scenario == 6 || scenario == 7)
            range_mode = scenario - 5;
        if (scenario == 9 || scenario == 10)
            range_mode = 3;
        struct input_device device;
        int result = open_input(&device, "/orca-test/evdev");
        if (scenario >= 4 && scenario <= 8) {
            assert(result < 0 && device.descriptor == -1);
            assert(fcntl(input_descriptor, F_GETFD) < 0 && errno == EBADF);
        } else {
            assert(result == 0 && device.descriptor == input_descriptor);
            if (scenario == 3) {
                // Relative pointers and keyboards do not need absolute ranges.
                assert(axis_queries == 0 && device.maximum_x == 0 && device.maximum_y == 0);
            } else {
                assert(axis_queries == 2 && mt_queries == (multitouch ? 2 : 0));
                assert(device.minimum_x == (range_mode == 3 ? 100 : 0));
                assert(device.maximum_x == (range_mode == 3 ? 1100 : 32767));
                assert(device.minimum_y == device.minimum_x && device.maximum_y == device.maximum_x);
                struct compositor server;
                server.width = 720; server.height = 1600;
                server.shell = server.active = 0;
                int pair[2];
                assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, pair) == 0);
                server.clients[0].socket_fd = pair[0];
                server.clients[0].id = 1;
                int x = range_mode == 3 ? 600 : 16383;
                int y = range_mode == 3 ? 850 : 24575;
                write_event(descriptors[1], EV_ABS, multitouch ? ABS_MT_POSITION_X : ABS_X, x);
                write_event(descriptors[1], EV_ABS, multitouch ? ABS_MT_POSITION_Y : ABS_Y, y);
                write_event(descriptors[1], EV_KEY, multitouch ? BTN_TOUCH : BTN_LEFT, 1);
                write_event(descriptors[1], EV_SYN, SYN_REPORT, 0);
                read_input(&server, &device);
                struct orca_ipc_message packet;
                int received = -1;
                assert(orca_ipc_receive(pair[1], &packet, &received) == 0 && received == -1);
                struct orca_surface_event event;
                memcpy(&event, packet.data, sizeof(event));
                assert(packet.opcode == ORCA_IPC_EVENT && event.value == ORCA_SURFACE_DOWN);
                assert(event.x == 359 && event.y == 1199);
                close(pair[1]);
            }
        }
        close(descriptors[1]);
    }
    input_descriptor = -1;
    puts("ORCA evdev capability discovery passed");
    return 0;
}
