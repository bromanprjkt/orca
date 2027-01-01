#define main compositor_entry_for_test
#include "../../graphics/native/compositor.cpp"
#undef main

#include <assert.h>

static void send_input(int descriptor, unsigned short type, unsigned short code, int value)
{
    struct input_event event{};
    event.type = type;
    event.code = code;
    event.value = value;

    assert(write(descriptor, &event, sizeof(event)) == (ssize_t)sizeof(event));
}

static struct orca_surface_event receive_event(int descriptor)
{
    struct orca_ipc_message packet;
    struct orca_surface_event event;
    int received;

    assert(orca_ipc_receive(descriptor, &packet, &received) == 0);
    assert(received == -1 && packet.opcode == ORCA_IPC_EVENT);
    memcpy(&event, packet.data, sizeof(event));
    return event;
}

int main(void)
{
    struct compositor server;
    server.width = 720;
    server.height = 1600;
    server.active = 0;
    server.shell = 1;
    server.locked = 0;
    struct input_device device;
    device.minimum_x = 100;
    device.maximum_x = 1100;
    device.minimum_y = 50;
    device.maximum_y = 2050;
    device.type = ORCA_SURFACE_POINTER;
    struct orca_surface_event event;
    int pipe_descriptors[2], pair[2], shell_pair[2];
    struct orca_ipc_message ignored;
    int received;

    for (int index = 0; index < ORCA_IPC_MAX_CLIENTS; ++index)
        server.clients[index].socket_fd = -1;
    assert(pipe2(pipe_descriptors, O_NONBLOCK | O_CLOEXEC) == 0);
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, pair) == 0);
    assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, shell_pair) == 0);
    server.clients[0].socket_fd = pair[0];
    server.clients[0].id = 42;
    server.clients[1].socket_fd = shell_pair[0];
    server.clients[1].id = 1;
    device.descriptor = pipe_descriptors[0];

    send_input(pipe_descriptors[1], EV_ABS, ABS_X, 600);
    send_input(pipe_descriptors[1], EV_ABS, ABS_Y, 1050);
    send_input(pipe_descriptors[1], EV_KEY, BTN_TOUCH, 1);
    send_input(pipe_descriptors[1], EV_SYN, SYN_REPORT, 0);
    read_input(&server, &device);
    event = receive_event(pair[1]);
    assert(event.type == ORCA_SURFACE_TOUCH && event.surface_id == 42);
    assert(event.value == ORCA_SURFACE_DOWN && event.x == 359 && event.y == 799);
    assert(orca_ipc_receive(shell_pair[1], &ignored, &received) == -EAGAIN);

    send_input(pipe_descriptors[1], EV_ABS, ABS_MT_SLOT, 0);
    send_input(pipe_descriptors[1], EV_ABS, ABS_MT_POSITION_X, 1100);
    send_input(pipe_descriptors[1], EV_ABS, ABS_MT_POSITION_Y, 50);
    send_input(pipe_descriptors[1], EV_ABS, ABS_MT_TRACKING_ID, 7);
    send_input(pipe_descriptors[1], EV_SYN, SYN_REPORT, 0);
    read_input(&server, &device);
    event = receive_event(pair[1]);
    assert(event.type == ORCA_SURFACE_TOUCH && event.value == ORCA_SURFACE_DOWN);
    assert(event.x == 719 && event.y == 0);
    send_input(pipe_descriptors[1], EV_ABS, ABS_MT_TRACKING_ID, -1);
    send_input(pipe_descriptors[1], EV_SYN, SYN_REPORT, 0);
    read_input(&server, &device);
    event = receive_event(pair[1]);
    assert(event.value == ORCA_SURFACE_UP);

    device.type = ORCA_SURFACE_POINTER;
    send_input(pipe_descriptors[1], EV_REL, REL_X, INT32_MAX);
    send_input(pipe_descriptors[1], EV_REL, REL_Y, INT32_MIN);
    send_input(pipe_descriptors[1], EV_KEY, BTN_LEFT, 1);
    send_input(pipe_descriptors[1], EV_SYN, SYN_REPORT, 0);
    read_input(&server, &device);
    event = receive_event(pair[1]);
    assert(event.type == ORCA_SURFACE_POINTER && event.x == 719 && event.y == 0);

    set_locked(&server, 1);
    receive_event(pair[1]);
    receive_event(pair[1]);
    receive_event(shell_pair[1]);
    receive_event(shell_pair[1]);
    send_input(pipe_descriptors[1], EV_KEY, KEY_A, 1);
    read_input(&server, &device);
    event = receive_event(shell_pair[1]);
    assert(event.type == ORCA_SURFACE_KEY && event.code == KEY_A && event.surface_id == 1);
    assert(orca_ipc_receive(pair[1], &ignored, &received) == -EAGAIN);

    close(pipe_descriptors[1]);
    close(pair[1]);
    close(shell_pair[1]);
    puts("ORCA evdev translation passed");
    return 0;
}
