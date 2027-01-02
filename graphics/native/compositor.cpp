#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "wire.h"
#include "output.h"
#include "resources.hpp"
#include "gpu.hpp"

#include <array>

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

struct client {
    int socket_fd = -1;
    int failed = 0;
    int presented = 0;
    uint32_t id = 0;
    uint32_t last_serial = 0;
    orca::mapped_region shared;
    orca::byte_buffer frame;

    client() = default;
    client(const client &) = delete;
    client &operator=(const client &) = delete;
    ~client() { clear(); }
    void clear() noexcept
    {
        if (socket_fd >= 0)
            close(socket_fd);
        socket_fd = -1;
        shared.reset();
        frame.reset();
        failed = presented = 0;
        id = last_serial = 0;
    }
};

struct input_device {
    int descriptor = -1;
    int minimum_x = 0, maximum_x = 0, minimum_y = 0, maximum_y = 0;
    int x = 0, y = 0, slot = 0;
    uint32_t type = 0, code = 0;
    int value = 0, changed = 0, button = 0;

    input_device() = default;
    input_device(const input_device &) = delete;
    input_device &operator=(const input_device &) = delete;
    ~input_device()
    {
        if (descriptor >= 0)
            close(descriptor);
    }
};

struct compositor {
    std::array<client, ORCA_IPC_MAX_CLIENTS> clients;
    std::array<input_device, 4> inputs;
    unsigned int input_count = 0;
    int listener = -1, shell = -1, active = -1, locked = 1, test_input = -1;
    int navigation = 0, dirty = 0, first_frame = 0;
    uint32_t next_id = 0, event_serial = 0, width = 0, height = 0;
    size_t bytes = 0;
    orca::byte_buffer canvas_storage, scratch;
    struct orca_graphics_surface canvas{};
    struct orca_output output{};
    orca::gpu_backend *gpu = nullptr;

    compositor() { output.file = -1; }
    compositor(const compositor &) = delete;
    compositor &operator=(const compositor &) = delete;
    ~compositor()
    {
        if (listener >= 0)
            close(listener);
        if (test_input >= 0)
            close(test_input);
        orca::gpu_close(gpu);
        orca_output_close(&output);
    }
};

static volatile sig_atomic_t running = 1;

static void stop_compositor(int number)
{
    (void)number;
    running = 0;
}

static int event_to(struct compositor *server, int slot, uint32_t type, int value,
                     uint32_t subject, const struct orca_surface_event *input)
{
    struct orca_ipc_message message = { .magic = ORCA_IPC_MAGIC, .version = ORCA_IPC_VERSION,
                                      .opcode = ORCA_IPC_EVENT, .serial = 0, .data = {} };
    struct orca_surface_event event{};
    event.type = type;
    event.value = value;
    event.surface_id = subject;
    struct client *client;

    if (slot < 0 || server->clients[slot].socket_fd < 0)
        return 0;
    client = &server->clients[slot];
    if (input != nullptr)
        event = *input;
    event.surface_id = subject;
    event.flags = 0;
    if (++server->event_serial == 0)
        ++server->event_serial;
    event.serial = server->event_serial;
    memcpy(message.data, &event, sizeof(event));
    if (orca_ipc_send(client->socket_fd, &message, -1) != 0) {
        client->failed = 1;
        return -EPIPE;
    }
    return 0;
}

static const char *output_backend(const struct compositor *server)
{
    return server->gpu ? "adreno-dmabuf" : server->output.mapping ? "fbdev" : "headless";
}

static void initialize_gpu(struct compositor *server, int framebuffer)
{
    const char *render = getenv("ORCA_GPU_RENDER_NODE");
    const char *kms = getenv("ORCA_GPU_KMS_CARD");
    if (framebuffer && render && kms) {
        const char *stage;
        int error;
        server->gpu = orca::gpu_open(server->width, server->height, render, kms, &stage, &error);
        if (!server->gpu)
            fprintf(stderr, "ORCA_NATIVE_GPU_FALLBACK stage=%s errno=%d backend=%s\n",
                    stage, -error, output_backend(server));
    } else if (framebuffer) {
        fprintf(stderr, "ORCA_NATIVE_GPU_FALLBACK stage=unconfigured-nodes errno=0 backend=fbdev\n");
    }
    printf("ORCA_NATIVE_RENDERER backend=%s renderer=%s app_raster=cpu composition=%s presentation=%s\n",
           output_backend(server), orca::gpu_renderer(server->gpu), server->gpu ? "gles2" : "cpu",
           server->gpu ? "simpledrm-copy" : server->output.mapping ? "fbdev-copy" : "file");
    fflush(stdout);
}

static int render(struct compositor *server)
{
    const bool visible = server->active >= 0 && server->clients[server->active].presented &&
                         (!server->locked || server->active == server->shell);
    const uint8_t *rgba = visible ? server->clients[server->active].frame.get() : nullptr;
    int result = 0;
    if (server->gpu) {
        const char *stage;
        result = orca::gpu_present(server->gpu, rgba, &stage);
        if (result != 0) {
            const int restored = orca::gpu_close(server->gpu);
            server->gpu = nullptr;
            server->first_frame = 0;
            if (restored != 0) {
                fprintf(stderr, "ORCA_NATIVE_GPU_FALLBACK_FAILED stage=restore errno=%d\n", -restored);
                return restored;
            }
            fprintf(stderr, "ORCA_NATIVE_GPU_FALLBACK stage=%s errno=%d backend=%s\n",
                    stage, -result, output_backend(server));
        }
    }
    if (!server->gpu) {
        struct orca_graphics_rect all = { 0, 0, server->width, server->height };
        struct orca_graphics_color black = { 0, 0, 0, 255 };
        result = orca_graphics_fill_rect(&server->canvas, &all, nullptr, black, ORCA_GRAPHICS_SOURCE);
        if (result != 0)
            return result;
        if (rgba) {
            struct orca_graphics_surface source;

            result = orca_graphics_surface_init(&source, server->clients[server->active].frame.get(),
                                                server->bytes, server->width, server->height,
                                                (size_t)server->width * 4);
            if (result != 0)
                return result;
            result = orca_graphics_blit(&server->canvas, 0, 0, &source, nullptr, nullptr, ORCA_GRAPHICS_SOURCE_OVER);
            if (result != 0)
                return result;
        }
        result = orca_output_present(&server->output, server->canvas.pixels);
    }
    if (result == 0) {
        server->dirty = 0;
        if (!server->first_frame && server->output.file >= 0 && visible) {
            printf("ORCA compositor first frame backend=%s width=%u height=%u\n",
                   output_backend(server), server->width, server->height);
            fflush(stdout);
            server->first_frame = 1;
        }
    }
    return result;
}

static void focus(struct compositor *server, int slot)
{
    int previous = server->active;

    if (slot == previous)
        return;
    server->active = slot;
    server->dirty = 1;
    server->navigation = 0;
    if (previous >= 0)
        event_to(server, previous, ORCA_SURFACE_FOCUS, 0, server->clients[previous].id, nullptr);
    if (slot >= 0)
        event_to(server, slot, ORCA_SURFACE_FOCUS, 1, server->clients[slot].id, nullptr);
}

static void go_home(struct compositor *server)
{
    focus(server, server->shell);
    if (server->shell >= 0)
        event_to(server, server->shell, ORCA_SURFACE_HOME, 1,
                  server->clients[server->shell].id, nullptr);
}

static void set_locked(struct compositor *server, int locked)
{
    unsigned int index;

    server->locked = locked;
    server->dirty = 1;
    if (locked)
        focus(server, server->shell);
    for (index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
        event_to(server, (int)index, ORCA_SURFACE_LOCK, locked, server->clients[index].id, nullptr);
}

static void remove_client(struct compositor *server, int slot)
{
    struct client *client = &server->clients[slot];
    uint32_t id = client->id;
    int was_shell = slot == server->shell;

    if (client->socket_fd < 0)
        return;
    client->clear();
    if (was_shell) {
        server->shell = -1;
        set_locked(server, 1);
    } else {
        event_to(server, server->shell, ORCA_SURFACE_CLIENT, 0, id, nullptr);
        if (server->active == slot)
            go_home(server);
    }
}

static int add_client(struct compositor *server, int descriptor, int system)
{
    orca::unique_fd connection(descriptor);
    struct ucred peer;
    socklen_t length = sizeof(peer);
    unsigned int count = 0;
    int slot = -1;

    if (getsockopt(descriptor, SOL_SOCKET, SO_PEERCRED, &peer, &length) < 0 || peer.uid != geteuid())
        return -EACCES;
    for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index) {
        if (server->clients[index].socket_fd < 0)
            slot = index;
        else
            ++count;
    }
    if (slot < 0 || (uint64_t)(count + 1) * server->bytes * 2 > ORCA_IPC_MEMORY_BUDGET ||
        server->next_id == UINT32_MAX)
        return -ENOSPC;
    orca::unique_fd backing(memfd_create("orca-surface", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (backing.get() < 0)
        return -errno;
    if (ftruncate(backing.get(), (off_t)server->bytes) < 0 ||
        fcntl(backing.get(), F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) < 0)
        return -errno;
    orca::mapped_region shared(mmap(nullptr, server->bytes, PROT_READ, MAP_SHARED,
                                   backing.get(), 0), server->bytes);
    if (!shared.valid())
        return -errno;
    orca::byte_buffer frame = orca::allocate_bytes(server->bytes);
    if (!frame)
        return -ENOMEM;
    struct client *client = &server->clients[slot];
    client->shared = std::move(shared);
    client->frame = std::move(frame);
    client->socket_fd = connection.release();
    client->id = ++server->next_id;
    if (system) {
        server->shell = slot;
        server->active = slot;
    }
    struct orca_ipc_message config = { .magic = ORCA_IPC_MAGIC, .version = ORCA_IPC_VERSION,
        .opcode = ORCA_IPC_CONFIG, .serial = 0, .data = {} };
    config.data[0] = client->id;
    config.data[1] = server->width;
    config.data[2] = server->height;
    config.data[3] = server->width * 4;
    config.data[4] = (uint32_t)server->bytes;
    config.data[5] = (uint32_t)system;
    config.data[6] = (uint32_t)server->locked;
    config.data[7] = (uint32_t)(server->active == slot);
    int result = orca_ipc_send(descriptor, &config, backing.get());
    if (result != 0) {
        remove_client(server, slot);
        return result;
    }
    if (!system)
        event_to(server, server->shell, ORCA_SURFACE_CLIENT, 1, client->id, nullptr);
    return 0;
}

static int capture_frame(struct compositor *server, int slot)
{
    struct client *client = &server->clients[slot];
    int first = !client->presented;
    size_t index;

    memcpy(server->scratch.get(), client->shared.data(), server->bytes);
    for (index = 0; index < server->bytes; index += 4) {
        if (server->scratch[index] > server->scratch[index + 3] ||
            server->scratch[index + 1] > server->scratch[index + 3] ||
            server->scratch[index + 2] > server->scratch[index + 3]) {
            return -EINVAL;
        }
    }
    memcpy(client->frame.get(), server->scratch.get(), server->bytes);
    client->presented = 1;
    if (slot == server->active)
        server->dirty = 1;
    if (first && slot != server->shell && !server->locked && server->shell >= 0)
        focus(server, slot);
    return 0;
}

static void request(struct compositor *server, int slot)
{
    struct orca_ipc_message message, reply = { .magic = ORCA_IPC_MAGIC,
        .version = ORCA_IPC_VERSION, .opcode = ORCA_IPC_REPLY, .serial = 0, .data = {} };
    struct client *client = &server->clients[slot];
    int descriptor = -1, result;

    result = orca_ipc_receive(client->socket_fd, &message, &descriptor);
    if (descriptor >= 0) {
        close(descriptor);
        result = -EPROTO;
    }
    if (result != 0 || message.serial == 0 || message.serial <= client->last_serial) {
        client->failed = 1;
        return;
    }
    for (unsigned int index = 1; index < 8; ++index) {
        if (message.data[index] != 0) {
            client->failed = 1;
            return;
        }
    }
    client->last_serial = message.serial;
    result = 0;
    if (message.opcode == ORCA_IPC_PRESENT && message.data[0] == 0) {
        result = capture_frame(server, slot);
    } else if (message.opcode == ORCA_IPC_LOCK && message.data[0] <= 1) {
        if (slot != server->shell)
            result = -EPERM;
        else
            set_locked(server, (int)message.data[0]);
    } else if (message.opcode == ORCA_IPC_HOME && message.data[0] == 0) {
        if (slot != server->shell)
            result = -EPERM;
        else
            go_home(server);
    } else if (message.opcode == ORCA_IPC_ACTIVATE) {
        int target = -1;

        for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
            if (server->clients[index].socket_fd >= 0 && server->clients[index].id == message.data[0])
                target = index;
        if (slot != server->shell)
            result = -EPERM;
        else if (target < 0 || !server->clients[target].presented)
            result = -ENOENT;
        else if (server->locked && target != server->shell)
            result = -EACCES;
        else
            focus(server, target);
    } else {
        client->failed = 1;
        return;
    }
    if (server->dirty && render(server) != 0) {
        running = 0;
        result = -EIO;
    }
    reply.serial = message.serial;
    reply.data[0] = (uint32_t)result;
    if (orca_ipc_send(client->socket_fd, &reply, -1) != 0)
        client->failed = 1;
}

static void input_event(struct compositor *server, struct orca_surface_event event)
{
    uint32_t navigation_height = server->height / 20;

    if (event.type < ORCA_SURFACE_POINTER || event.type > ORCA_SURFACE_KEY ||
        event.value < ORCA_SURFACE_UP || event.value > ORCA_SURFACE_MOTION ||
        (event.type == ORCA_SURFACE_KEY && event.code > KEY_MAX))
        return;
    if (event.type == ORCA_SURFACE_KEY &&
        (event.code == KEY_HOME || event.code == KEY_HOMEPAGE)) {
        if (event.value == ORCA_SURFACE_DOWN && !server->locked)
            go_home(server);
        return;
    }
    if (event.type != ORCA_SURFACE_KEY) {
        if (event.x < 0 || event.y < 0 || (uint32_t)event.x >= server->width ||
            (uint32_t)event.y >= server->height)
            return;
        if (navigation_height > 48)
            navigation_height = 48;
        if (!server->locked && navigation_height > 0 && event.value == ORCA_SURFACE_DOWN &&
            (uint32_t)event.y >= server->height - navigation_height)
            server->navigation = 1;
        if (server->navigation) {
            if (event.value == ORCA_SURFACE_UP) {
                server->navigation = 0;
                go_home(server);
            }
            return;
        }
    }
    if (event.type == ORCA_SURFACE_KEY && event.code == KEY_POWER && event.value == ORCA_SURFACE_DOWN)
        set_locked(server, 1);
    if (server->active >= 0 && (!server->locked || server->active == server->shell))
        event_to(server, server->active, event.type, event.value,
                  server->clients[server->active].id, &event);
}

static int scale(int value, int minimum, int maximum, uint32_t extent)
{
    int64_t position;

    if (maximum <= minimum)
        return value < 0 ? 0 : (uint32_t)value >= extent ? (int)extent - 1 : value;
    position = ((int64_t)value - minimum) * (extent - 1) / ((int64_t)maximum - minimum);
    return position < 0 ? 0 : position >= extent ? (int)extent - 1 : (int)position;
}

static int open_input(struct input_device *device, const char *path)
{
    std::array<unsigned char, (ABS_CNT + 7) / 8> axes{};
    struct input_absinfo x{}, y{};
    struct stat status;
    unsigned int x_axis = ABS_X, y_axis = ABS_Y;
    int version;

    device->descriptor = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (device->descriptor < 0)
        return -errno;
    /* Linux uses the low 32 request bits. musl exposes an int argument. */
    static_assert(sizeof(int) == sizeof(uint32_t), "Linux ioctl requires 32-bit int");
    if (fstat(device->descriptor, &status) < 0 || !S_ISCHR(status.st_mode) ||
        ioctl(device->descriptor, (int)EVIOCGVERSION, &version) < 0) {
        close(device->descriptor);
        device->descriptor = -1;
        return -EINVAL;
    }
    if (ioctl(device->descriptor, (int)EVIOCGBIT(EV_ABS, axes.size()), axes.data()) < 0) {
        int error = errno;
        close(device->descriptor);
        device->descriptor = -1;
        return -error;
    }
    auto supports = [&axes](unsigned int code) noexcept {
        return (axes[code / 8] & (1u << (code % 8))) != 0;
    };
    // EVIOCGABS can succeed with a zeroed record for an unsupported axis.
    // Select one advertised coordinate pair before reading its ranges.
    if (supports(ABS_MT_POSITION_X) && supports(ABS_MT_POSITION_Y)) {
        x_axis = ABS_MT_POSITION_X;
        y_axis = ABS_MT_POSITION_Y;
    }
    if (supports(x_axis) && supports(y_axis)) {
        int result = 0;
        if (ioctl(device->descriptor, (int)EVIOCGABS(x_axis), &x) < 0 ||
            ioctl(device->descriptor, (int)EVIOCGABS(y_axis), &y) < 0)
            result = -errno;
        else if (x.maximum <= x.minimum || y.maximum <= y.minimum)
            result = -EINVAL;
        if (result != 0) {
            close(device->descriptor);
            device->descriptor = -1;
            return result;
        }
        device->minimum_x = x.minimum;
        device->maximum_x = x.maximum;
        device->minimum_y = y.minimum;
        device->maximum_y = y.maximum;
    } else if (supports(ABS_X) || supports(ABS_Y) ||
               supports(ABS_MT_POSITION_X) || supports(ABS_MT_POSITION_Y)) {
        close(device->descriptor);
        device->descriptor = -1;
        return -EINVAL;
    }
    device->type = ORCA_SURFACE_POINTER;
    return 0;
}

static void read_input(struct compositor *server, struct input_device *device)
{
    struct input_event event;
    unsigned int budget = 64;

    while (budget-- && read(device->descriptor, &event, sizeof(event)) == (ssize_t)sizeof(event)) {
        if (event.type == EV_ABS && event.code == ABS_MT_SLOT)
            device->slot = event.value;
        if (event.type == EV_ABS && device->slot == 0) {
            if (event.code == ABS_X || event.code == ABS_MT_POSITION_X) {
                device->x = scale(event.value, device->minimum_x, device->maximum_x, server->width);
                device->changed = 1;
            } else if (event.code == ABS_Y || event.code == ABS_MT_POSITION_Y) {
                device->y = scale(event.value, device->minimum_y, device->maximum_y, server->height);
                device->changed = 1;
            } else if (event.code == ABS_MT_TRACKING_ID) {
                device->type = ORCA_SURFACE_TOUCH;
                device->value = event.value < 0 ? ORCA_SURFACE_UP : ORCA_SURFACE_DOWN;
                device->button = 1;
            }
        } else if (event.type == EV_REL && (event.code == REL_X || event.code == REL_Y)) {
            int64_t moved = (event.code == REL_X ? device->x : device->y) + (int64_t)event.value;
            int value = moved < 0 ? 0 : moved > INT32_MAX ? INT32_MAX : (int)moved;

            if (event.code == REL_X)
                device->x = scale(value, 0, 0, server->width);
            else
                device->y = scale(value, 0, 0, server->height);
            device->changed = 1;
        } else if (event.type == EV_KEY) {
            if (event.code == BTN_LEFT || event.code == BTN_TOUCH) {
                device->type = event.code == BTN_TOUCH ? ORCA_SURFACE_TOUCH : ORCA_SURFACE_POINTER;
                device->code = event.code;
                device->value = event.value;
                device->button = 1;
            } else {
                input_event(server, orca_surface_event{ .type = ORCA_SURFACE_KEY,
                    .serial = 0, .surface_id = 0, .flags = 0, .x = 0, .y = 0,
                    .code = event.code, .value = event.value });
            }
        } else if (event.type == EV_SYN && event.code == SYN_REPORT) {
            if (device->button || device->changed)
                input_event(server, orca_surface_event{ .type = device->type,
                    .serial = 0, .surface_id = 0, .flags = 0, .x = device->x, .y = device->y, .code = device->code,
                    .value = device->button ? device->value : ORCA_SURFACE_MOTION });
            device->button = 0;
            device->changed = 0;
        }
    }
}

static int number(const char *text, uint32_t *value)
{
    char *end;
    unsigned long parsed;

    if (text[0] < '0' || text[0] > '9')
        return -EINVAL;
    errno = 0;
    parsed = strtoul(text, &end, 10);
    if (errno || *end || parsed > INT32_MAX)
        return -EINVAL;
    *value = (uint32_t)parsed;
    return 0;
}

static pid_t launch_shell(struct compositor *server, const char *program, const char *socket_path,
                           char **arguments)
{
    int pair[2];
    pid_t child;

    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, pair) < 0)
        return -1;
    child = fork();
    if (child == 0) {
        char descriptor[32];

        close(pair[0]);
        snprintf(descriptor, sizeof(descriptor), "%d", pair[1]);
        if (fcntl(pair[1], F_SETFD, 0) < 0 || setenv("ORCA_SURFACE_FD", descriptor, 1) < 0 ||
            setenv("ORCA_DISPLAY", socket_path, 1) < 0)
            _exit(126);
        execv(program, arguments);
        _exit(127);
    }
    close(pair[1]);
    if (child < 0) {
        close(pair[0]);
        return -1;
    }
    if (add_client(server, pair[0], 1) != 0) {
        kill(child, SIGTERM);
        waitpid(child, nullptr, 0);
        return -1;
    }
    return child;
}

int main(int argc, char **argv)
{
    struct compositor server;
    struct sockaddr_un address{};
    address.sun_family = AF_UNIX;
    struct stat socket_status{}, current;
    const char *socket_path = nullptr, *output_path = nullptr, *shell_program = nullptr, *console_path = nullptr;
    char *shell_arguments[10] = { nullptr };
    unsigned int argument_count = 0;
    int framebuffer = 0, bound = 0, ready = 0, exit_status = 1;
    pid_t child = 0;

    for (int index = 1; index < argc; ++index) {
        const char *option = argv[index];
        uint32_t value;

        if (!strcmp(option, "--help")) {
            puts("orca-compositor --socket PATH --width N --height N [--shell EXECUTABLE] [--shell-arg ARG] [--output NEW_RGBA_FILE | --fbdev DEVICE] [--tty /dev/tty0] [--input EVDEV] [--test-input-fd FD]");
            return 0;
        }
        if (++index == argc)
            goto done;
        if (!strcmp(option, "--socket"))
            socket_path = argv[index];
        else if (!strcmp(option, "--shell"))
            shell_program = argv[index];
        else if (!strcmp(option, "--tty") && console_path == nullptr)
            console_path = argv[index];
        else if (!strcmp(option, "--shell-arg") && argument_count < 8)
            shell_arguments[++argument_count] = argv[index];
        else if (!strcmp(option, "--output") || !strcmp(option, "--fbdev")) {
            if (output_path != nullptr)
                goto done;
            output_path = argv[index];
            framebuffer = !strcmp(option, "--fbdev");
        } else if (!strcmp(option, "--width") && number(argv[index], &value) == 0) {
            server.width = value;
        } else if (!strcmp(option, "--height") && number(argv[index], &value) == 0) {
            server.height = value;
        } else if (!strcmp(option, "--test-input-fd") && number(argv[index], &value) == 0) {
            server.test_input = (int)value;
        } else if (!strcmp(option, "--input") && server.input_count < 4 &&
                   open_input(&server.inputs[server.input_count], argv[index]) == 0) {
            ++server.input_count;
        } else {
            goto done;
        }
    }
    if (framebuffer && server.width == 0 && server.height == 0 &&
        orca_output_geometry(output_path, &server.width, &server.height) != 0)
        goto done;
    server.bytes = (size_t)server.width * server.height * 4;
    if (!server.width || !server.height || server.width > ORCA_IPC_MAX_DIMENSION ||
        server.height > ORCA_IPC_MAX_DIMENSION || server.bytes > ORCA_IPC_MAX_BYTES ||
        orca_ipc_private_path(socket_path) != 0 || (shell_program && shell_program[0] != '/') ||
        (argument_count != 0 && shell_program == nullptr) || (console_path && !framebuffer))
        goto done;
    if (server.test_input >= 0) {
        struct stat input_status;

        if (fstat(server.test_input, &input_status) < 0 || !S_ISFIFO(input_status.st_mode) ||
            fcntl(server.test_input, F_SETFD, FD_CLOEXEC) < 0 ||
            fcntl(server.test_input, F_SETFL, O_NONBLOCK) < 0)
            goto done;
    }
    server.canvas_storage = orca::allocate_bytes(server.bytes);
    server.scratch = orca::allocate_bytes(server.bytes);
    server.canvas.pixels = server.canvas_storage.get();
    if (!server.canvas_storage || !server.scratch)
        goto done;
    orca_graphics_surface_init(&server.canvas, server.canvas.pixels, server.bytes,
                               server.width, server.height, (size_t)server.width * 4);
    if (orca_output_open(&server.output, output_path, framebuffer, server.width, server.height) != 0)
        goto done;
    if (console_path && orca_output_console(&server.output, console_path) != 0)
        goto done;
    initialize_gpu(&server, framebuffer);
    server.listener = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (server.listener < 0)
        goto done;
    memcpy(address.sun_path, socket_path, strlen(socket_path) + 1);
    umask(0077);
    if (bind(server.listener, (struct sockaddr *)&address, sizeof(address)) < 0)
        goto done;
    bound = 1;
    if (lstat(socket_path, &socket_status) < 0 || listen(server.listener, ORCA_IPC_MAX_CLIENTS) < 0)
        goto done;
    shell_arguments[0] = (char *)shell_program;
    if (shell_program != nullptr &&
        (child = launch_shell(&server, shell_program, socket_path, shell_arguments)) < 0)
        goto done;
    signal(SIGTERM, stop_compositor);
    signal(SIGINT, stop_compositor);
    if (render(&server) != 0)
        goto done;
    puts("ORCA compositor ready");
    fflush(stdout);
    ready = 1;
    while (running) {
        struct pollfd descriptors[ORCA_IPC_MAX_CLIENTS + 6];
        int result;

        descriptors[0] = pollfd{ .fd = server.listener, .events = POLLIN, .revents = 0 };
        for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
            descriptors[index + 1] = pollfd{ .fd = server.clients[index].socket_fd, .events = POLLIN, .revents = 0 };
        descriptors[ORCA_IPC_MAX_CLIENTS + 1] = pollfd{ .fd = server.test_input, .events = POLLIN, .revents = 0 };
        for (unsigned int index = 0; index < server.input_count; ++index)
            descriptors[ORCA_IPC_MAX_CLIENTS + 2 + index] =
                pollfd{ .fd = server.inputs[index].descriptor, .events = POLLIN, .revents = 0 };
        result = poll(descriptors, ORCA_IPC_MAX_CLIENTS + 2 + server.input_count, 200);
        if (result < 0 && errno != EINTR)
            goto done;
        if (descriptors[0].revents & POLLIN) {
            int peer = accept4(server.listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);

            if (peer >= 0)
                add_client(&server, peer, 0);
        }
        for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index) {
            if (descriptors[index + 1].revents & (POLLERR | POLLHUP | POLLNVAL))
                server.clients[index].failed = 1;
            else if (descriptors[index + 1].revents & POLLIN)
                request(&server, index);
        }
        if (descriptors[ORCA_IPC_MAX_CLIENTS + 1].revents & POLLIN) {
            struct orca_surface_event event;
            unsigned int budget = 64;

            while (budget-- && read(server.test_input, &event, sizeof(event)) == (ssize_t)sizeof(event))
                input_event(&server, event);
        }
        if (descriptors[ORCA_IPC_MAX_CLIENTS + 1].revents & POLLHUP) {
            close(server.test_input);
            server.test_input = -1;
        }
        for (unsigned int index = 0; index < server.input_count; ++index) {
            if (descriptors[ORCA_IPC_MAX_CLIENTS + 2 + index].revents & POLLIN)
                read_input(&server, &server.inputs[index]);
            if (descriptors[ORCA_IPC_MAX_CLIENTS + 2 + index].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                close(server.inputs[index].descriptor);
                server.inputs[index].descriptor = -1;
                server.navigation = 0;
            }
        }
        for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
            if (server.clients[index].failed)
                remove_client(&server, index);
        if (server.dirty && render(&server) != 0)
            goto done;
        if (child > 0 && waitpid(child, nullptr, WNOHANG) == child)
            child = 0;
    }
    exit_status = 0;
done:
    if (ready) {
        server.active = -1;
        server.locked = 1;
        render(&server);
        for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
            event_to(&server, index, ORCA_SURFACE_CLOSE, 1, server.clients[index].id, nullptr);
    }
    if (child > 0) {
        kill(child, SIGTERM);
        for (unsigned int index = 0; index < 20; ++index) {
            if (waitpid(child, nullptr, WNOHANG) == child) {
                child = 0;
                break;
            }
            usleep(10000);
        }
        if (child > 0) {
            kill(child, SIGKILL);
            waitpid(child, nullptr, 0);
        }
    }
    for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
        remove_client(&server, index);
    if (bound && lstat(socket_path, &current) == 0 && current.st_dev == socket_status.st_dev &&
        current.st_ino == socket_status.st_ino)
        unlink(socket_path);
    if (exit_status != 0)
        fputs("ORCA compositor initialization or output failed\n", stderr);
    return exit_status;
}
