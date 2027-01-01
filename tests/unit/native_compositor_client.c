#define _POSIX_C_SOURCE 200809L
#include <orca/surface.h>

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fill(struct orca_surface *surface, unsigned int red, unsigned int green,
                 unsigned int blue, unsigned int alpha)
{
    const struct orca_graphics_surface *graphics = orca_surface_graphics(surface);
    struct orca_graphics_rect rectangle = { 0, 0, graphics->width, graphics->height };
    struct orca_graphics_color color = { (uint8_t)red, (uint8_t)green, (uint8_t)blue, (uint8_t)alpha };
    int result = orca_graphics_fill_rect(graphics, &rectangle, NULL, color, ORCA_GRAPHICS_SOURCE);

    return result == 0 ? orca_surface_present(surface) : result;
}

int main(int argc, char **argv)
{
    struct orca_surface *surface = NULL;
    const char *inherited = getenv("ORCA_SURFACE_FD");
    int result, system = inherited != NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (system) {
        for (int index = 1; index < argc; ++index)
            printf("ARG %s\n", argv[index]);
        result = orca_surface_adopt(atoi(inherited), &surface);
        unsetenv("ORCA_SURFACE_FD");
    } else {
        result = orca_surface_connect(argc == 2 ? argv[1] : getenv("ORCA_DISPLAY"), &surface);
    }
    if (result != 0) {
        printf("CONNECT %d\n", result);
        return 2;
    }
    printf("READY %u %d %u %u\n", orca_surface_id(surface), orca_surface_is_system(surface),
           orca_surface_graphics(surface)->width, orca_surface_graphics(surface)->height);
    result = system ? fill(surface, 0, 0, 180, 255) : fill(surface, 180, 0, 0, 255);
    printf("RESULT present %d\n", result);
    for (;;) {
        struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN };
        struct orca_surface_event event;
        char line[128], command[32];
        unsigned int a, b, c, d;

        if (poll(&input, 1, 0) > 0 && (input.revents & (POLLIN | POLLHUP))) {
            if (fgets(line, sizeof(line), stdin) == NULL)
                break;
            if (sscanf(line, "%31s", command) != 1)
                continue;
            if (!strcmp(command, "quit"))
                break;
            if (!strcmp(command, "fill") && sscanf(line, "%*s %u %u %u %u", &a, &b, &c, &d) == 4)
                result = fill(surface, a, b, c, d);
            else if (!strcmp(command, "unlock"))
                result = orca_surface_set_locked(surface, 0);
            else if (!strcmp(command, "lock"))
                result = orca_surface_set_locked(surface, 1);
            else if (!strcmp(command, "home"))
                result = orca_surface_home(surface);
            else if (!strcmp(command, "activate") && sscanf(line, "%*s %u", &a) == 1)
                result = orca_surface_activate(surface, a);
            else if (!strcmp(command, "invalid")) {
                orca_surface_graphics(surface)->pixels[0] = 255;
                orca_surface_graphics(surface)->pixels[3] = 0;
                result = orca_surface_present(surface);
            } else
                result = -1;
            printf("RESULT %s %d\n", command, result);
        }
        result = orca_surface_wait_event(surface, &event, 10);
        if (result < 0) {
            printf("DISCONNECTED %d\n", result);
            break;
        }
        if (result == 1)
            printf("EVENT %u %u %d %d %u %d\n", event.type, event.surface_id, event.x,
                   event.y, event.code, event.value);
    }
    orca_surface_close(surface);
    return 0;
}
