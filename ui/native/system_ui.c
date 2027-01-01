#define _GNU_SOURCE
#include <orca/application.h>
#include <orca/power.h>
#include <orca/surface.h>
#include <orca/ui.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum page { PAGE_LOCK, PAGE_HOME, PAGE_SETTINGS };
enum control { CONTROL_OPEN = 1, CONTROL_CALCULATOR, CONTROL_SETTINGS, CONTROL_TERMINAL, CONTROL_LOCK, CONTROL_BACK };

struct power_worker {
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    const char *directory;
    struct orca_power_snapshot snapshot;
    int error;
    int stopping;
};

struct session {
    struct orca_surface *surface;
    struct orca_ui_context ui;
    struct orca_ui_pointer pointer;
    struct orca_application_process *application;
    const char *application_id;
    struct power_worker power;
    struct orca_power_snapshot rendered_power;
    enum page page;
    uint32_t application_surface;
    const char *applications;
    const char *display;
    const char *message;
    int visible;
    int lab_root;
};

static const struct orca_graphics_color white = { 239, 245, 255, 255 };
static const struct orca_graphics_color secondary = { 159, 182, 213, 255 };
static const struct orca_graphics_color blue = { 40, 107, 226, 255 };
static const struct orca_graphics_color panel = { 27, 43, 67, 255 };
static volatile sig_atomic_t running = 1;

static void stop(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static void unavailable(struct orca_power_snapshot *snapshot)
{
    *snapshot = (struct orca_power_snapshot){ .api_version = ORCA_POWER_API_VERSION,
        .capacity_percent = -1, .voltage_mv = -1, .cycle_count = -1 };
}

static void *read_power(void *argument)
{
    struct power_worker *worker = argument;
    for (;;) {
        struct orca_power_snapshot snapshot;
        struct timespec next;
        int error = orca_power_read(worker->directory, &snapshot);
        if (error != 0)
            unavailable(&snapshot);
        pthread_mutex_lock(&worker->mutex);
        worker->snapshot = snapshot;
        worker->error = error;
        clock_gettime(CLOCK_REALTIME, &next);
        next.tv_sec += 5;
        while (!worker->stopping) {
            int result = pthread_cond_timedwait(&worker->changed, &worker->mutex, &next);
            if (result != 0)
                break;
        }
        if (worker->stopping) {
            pthread_mutex_unlock(&worker->mutex);
            break;
        }
        pthread_mutex_unlock(&worker->mutex);
    }
    return NULL;
}

static uint32_t unit(const struct session *session)
{
    uint32_t value = session->ui.surface.width / 360;
    return value < 1 ? 1 : value > 4 ? 4 : value;
}

static struct orca_graphics_rect control_rectangle(const struct session *session, enum control control)
{
    uint32_t u = unit(session), w = session->ui.surface.width, h = session->ui.surface.height;
    uint32_t margin = 20 * u, button_height = 52 * u;
    switch (control) {
    case CONTROL_OPEN:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h * 2 / 3),
                                            w - margin * 2, button_height };
    case CONTROL_CALCULATOR:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h / 3),
                                            w - margin * 2, button_height };
    case CONTROL_SETTINGS:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h / 3 + 68 * u),
                                            w - margin * 2, button_height };
    case CONTROL_TERMINAL:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h / 3 + 136 * u),
                                            w - margin * 2, button_height };
    case CONTROL_LOCK:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h - 92 * u),
                                            w - margin * 2, button_height };
    case CONTROL_BACK:
        return (struct orca_graphics_rect){ (int32_t)margin, (int32_t)(h - 92 * u),
                                            w - margin * 2, button_height };
    }
    return (struct orca_graphics_rect){ 0, 0, 0, 0 };
}

static int text(struct session *session, int32_t x, int32_t y, const char *label,
                 uint32_t scale, struct orca_graphics_color color)
{
    return orca_ui_text(&session->ui, x, y, label, scale, color);
}

static int centered(struct session *session, int32_t y, const char *label,
                     uint32_t scale, struct orca_graphics_color color)
{
    uint32_t width;
    int result = orca_ui_text_width(label, scale, &width);
    if (result != 0)
        return result;
    return text(session, (int32_t)((int64_t)session->ui.surface.width - width) / 2, y, label, scale, color);
}

static int button(struct session *session, enum control control, const char *label,
                   struct orca_graphics_color background)
{
    uint32_t scale = unit(session) * 2;
    return orca_ui_button(&session->ui, control_rectangle(session, control), label, scale,
                           session->pointer.active_id == (uint32_t)control, background, white);
}

static const char *charge_status(const struct orca_power_snapshot *power)
{
    if (!(power->valid & ORCA_POWER_STATUS))
        return "Unavailable";
    switch (power->status) {
    case ORCA_CHARGE_CHARGING: return "Charging";
    case ORCA_CHARGE_FULL: return "Full";
    case ORCA_CHARGE_DISCHARGING: return "Discharging";
    case ORCA_CHARGE_NOT_CHARGING: return "Not charging";
    default: return "Unavailable";
    }
}

static int render(struct session *session)
{
    struct orca_power_snapshot power;
    struct tm local;
    time_t now = time(NULL);
    char clock[16], capacity[32], value[64];
    uint32_t u = unit(session), w = session->ui.surface.width, h = session->ui.surface.height;
    int result;
    pthread_mutex_lock(&session->power.mutex);
    power = session->power.snapshot;
    pthread_mutex_unlock(&session->power.mutex);
    session->rendered_power = power;
    if (localtime_r(&now, &local) == NULL || strftime(clock, sizeof(clock), "%H:%M", &local) == 0)
        memcpy(clock, "--:--", 6);
    if (power.valid & ORCA_POWER_CAPACITY)
        snprintf(capacity, sizeof(capacity), "%d%%", power.capacity_percent);
    else
        memcpy(capacity, "--%", 4);
    result = orca_ui_clear(&session->ui, (struct orca_graphics_color){ 8, 20, 38, 255 });
    if (result != 0)
        return result;
    result = text(session, (int32_t)(20 * u), (int32_t)(14 * u), clock, u * 2, white);
    if (result != 0)
        return result;
    result = text(session, (int32_t)(w - 62 * u), (int32_t)(14 * u), capacity, u * 2, white);
    if (result != 0)
        return result;
    if (session->page == PAGE_LOCK) {
        result = centered(session, (int32_t)(h / 4), clock, u > 1 ? 8 : 6, white);
        if (result == 0)
            result = centered(session, (int32_t)(h / 4 + 64 * u), "ORCA", u > 2 ? 8 : u * 3, secondary);
        if (result == 0)
            result = button(session, CONTROL_OPEN, "Open", blue);
        if (result == 0)
            result = centered(session, (int32_t)(h * 2 / 3 + 68 * u), "Preview lock - no PIN", u, secondary);
    } else if (session->page == PAGE_HOME) {
        result = text(session, (int32_t)(20 * u), (int32_t)(h / 6), "ORCA", u > 2 ? 8 : u * 4, white);
        if (result == 0)
            result = text(session, (int32_t)(20 * u), (int32_t)(h / 6 + 42 * u),
                          "Native development", u, secondary);
        if (result == 0)
            result = button(session, CONTROL_CALCULATOR, "Calculator", blue);
        if (result == 0)
            result = button(session, CONTROL_SETTINGS, "Settings", panel);
        if (result == 0)
            result = button(session, CONTROL_TERMINAL, "Terminal", panel);
        if (result == 0)
            result = button(session, CONTROL_LOCK, "Lock", panel);
    } else {
        const uint32_t left = 20 * u;
        uint32_t top = h / 6;
        result = text(session, (int32_t)left, (int32_t)top, "Settings", u > 2 ? 8 : u * 3, white);
        top += 48 * u;
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)top, "Battery", u * 2, secondary);
        snprintf(value, sizeof(value), "Capacity %s", power.valid & ORCA_POWER_CAPACITY ? capacity : "unavailable");
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 30 * u), value, u, white);
        snprintf(value, sizeof(value), "Status %s", charge_status(&power));
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 52 * u), value, u, white);
        if (power.valid & ORCA_POWER_VOLTAGE)
            snprintf(value, sizeof(value), "Voltage %d mV", power.voltage_mv);
        else
            memcpy(value, "Voltage unavailable", 20);
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 74 * u), value, u, white);
        if (power.valid & ORCA_POWER_CYCLES)
            snprintf(value, sizeof(value), "Cycles %d", power.cycle_count);
        else
            memcpy(value, "Cycles unavailable", 19);
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 96 * u), value, u, white);
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 130 * u), "Power data is read-only", u, secondary);
        if (result == 0)
            result = text(session, (int32_t)left, (int32_t)(top + 152 * u), "Radio and audio pending", u, secondary);
        if (result == 0)
            result = button(session, CONTROL_BACK, "Home", panel);
    }
    if (result == 0 && session->message != NULL)
        result = centered(session, (int32_t)(h - 118 * u), session->message, u, secondary);
    if (result == 0)
        result = orca_ui_panel(&session->ui, (struct orca_graphics_rect){ (int32_t)(w / 2 - 30 * u),
                          (int32_t)(h - 15 * u), 60 * u, 3 * u }, u, white);
    return result;
}

static int launch_application(struct session *session, const char *application_id)
{
    struct orca_application_options options = { .api_version = ORCA_APPLICATION_API_VERSION,
        .stdin_fd = -1, .stdout_fd = STDOUT_FILENO, .stderr_fd = STDERR_FILENO, .ipc_fd = -1 };
    struct orca_application_metadata metadata;
    char display[ORCA_APPLICATION_MAX_STRING + 1];
    const char *environment[1];
    int directory, bundle, result;
    if (session->application != NULL && strcmp(session->application_id, application_id) == 0) {
        if (session->application_surface != 0)
            return orca_surface_activate(session->surface, session->application_surface);
        return 0;
    }
    if (session->application != NULL) {
        struct orca_application_result child;
        result = orca_application_terminate(session->application, 1500, &child);
        if (result != 0)
            return result;
        orca_application_destroy(session->application);
        session->application = NULL;
        session->application_id = NULL;
        session->application_surface = 0;
    }
    directory = open(session->applications, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (directory < 0)
        return -errno;
    bundle = openat(directory, application_id, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    close(directory);
    if (bundle < 0)
        return -errno;
    result = orca_application_read_metadata(bundle, &metadata);
    if (result == 0 && strcmp(metadata.id, application_id) != 0)
        result = -EINVAL;
    if (result == 0 && snprintf(display, sizeof(display), "ORCA_DISPLAY=%s", session->display) >= (int)sizeof(display))
        result = -E2BIG;
    if (result == 0) {
        environment[0] = display;
        options.environment_count = 1;
        options.environment = environment;
        options.flags = session->lab_root ? ORCA_APPLICATION_LAB_ALLOW_ROOT : 0;
        result = orca_application_launch(bundle, &options, &session->application);
        if (result == 0)
            session->application_id = application_id;
    }
    close(bundle);
    return result;
}

static int activate(struct session *session, enum control control)
{
    int result = 0;
    session->message = NULL;
    orca_ui_cancel(&session->pointer);
    if (control == CONTROL_OPEN && session->page == PAGE_LOCK) {
        result = orca_surface_set_locked(session->surface, 0);
        if (result == 0)
            session->page = PAGE_HOME;
    } else if ((control == CONTROL_CALCULATOR || control == CONTROL_TERMINAL) && session->page == PAGE_HOME) {
        if (control == CONTROL_TERMINAL && geteuid() == 0) {
            session->message = "Terminal needs a regular user";
            return 0;
        }
        result = launch_application(session, control == CONTROL_CALCULATOR ? "org.orca.calculator" : "org.orca.terminal");
        if (result != 0) {
            fprintf(stderr, "ORCA_NATIVE_APP_LAUNCH_FAILED errno=%d\n", -result);
            session->message = "App unavailable";
            result = 0;
        }
    } else if (control == CONTROL_SETTINGS && session->page == PAGE_HOME) {
        session->page = PAGE_SETTINGS;
    } else if (control == CONTROL_BACK && session->page == PAGE_SETTINGS) {
        session->page = PAGE_HOME;
    } else if (control == CONTROL_LOCK && session->page != PAGE_LOCK) {
        result = orca_surface_set_locked(session->surface, 1);
        if (result == 0)
            session->page = PAGE_LOCK;
    }
    return result;
}

static int pointer_event(struct session *session, const struct orca_surface_event *event)
{
    enum control controls[4];
    unsigned count = 0, index;
    if (session->page == PAGE_LOCK)
        controls[count++] = CONTROL_OPEN;
    else if (session->page == PAGE_HOME) {
        controls[count++] = CONTROL_CALCULATOR;
        controls[count++] = CONTROL_SETTINGS;
        controls[count++] = CONTROL_TERMINAL;
        controls[count++] = CONTROL_LOCK;
    } else {
        controls[count++] = CONTROL_BACK;
    }
    for (index = 0; index < count; ++index) {
        enum control control = controls[index];
        struct orca_graphics_rect rectangle = control_rectangle(session, control);
        if (event->value == ORCA_SURFACE_DOWN)
            orca_ui_press(&session->pointer, (uint32_t)control, rectangle, event->x, event->y);
        if (event->value == ORCA_SURFACE_UP &&
            orca_ui_release(&session->pointer, (uint32_t)control, rectangle, event->x, event->y) == 1)
            return activate(session, control);
    }
    return 0;
}

static int event(struct session *session, const struct orca_surface_event *event)
{
    if (event->type == ORCA_SURFACE_FOCUS) {
        session->visible = event->value != 0;
        orca_ui_cancel(&session->pointer);
    } else if (event->type == ORCA_SURFACE_LOCK) {
        orca_ui_cancel(&session->pointer);
        if (event->value)
            session->page = PAGE_LOCK;
    } else if (event->type == ORCA_SURFACE_CLIENT) {
        if (event->value)
            session->application_surface = event->surface_id;
        else if (session->application_surface == event->surface_id)
            session->application_surface = 0;
    } else if (event->type == ORCA_SURFACE_HOME) {
        session->visible = 1;
        orca_ui_cancel(&session->pointer);
        if (session->page != PAGE_LOCK)
            session->page = PAGE_HOME;
    } else if (event->type == ORCA_SURFACE_CLOSE) {
        running = 0;
    } else if ((event->type == ORCA_SURFACE_TOUCH || event->type == ORCA_SURFACE_POINTER) && session->visible) {
        return pointer_event(session, event);
    } else if (event->type == ORCA_SURFACE_KEY && event->value == ORCA_SURFACE_DOWN) {
        if (event->code == KEY_POWER)
            return activate(session, CONTROL_LOCK);
        if (event->code == KEY_ESC && session->page != PAGE_LOCK) {
            session->page = PAGE_HOME;
            return orca_surface_home(session->surface);
        }
    }
    return 0;
}

static void usage(void)
{
    puts("Usage: orca-system-ui [--applications DIR] [--power-sysfs DIR] [--lab-allow-root]");
    puts("Requires an inherited ORCA compositor System UI descriptor. Experimental UI lock has no PIN authentication.");
}

int main(int argc, char **argv)
{
    struct session session;
    struct sigaction action;
    const char *descriptor = getenv("ORCA_SURFACE_FD");
    const char *power_directory = "/sys/class/power_supply";
    char *end = NULL;
    long socket_fd;
    int index, result, last_page = -1;
    memset(&session, 0, sizeof(session));
    session.applications = "/usr/lib/orca/applications";
    session.display = getenv("ORCA_DISPLAY");
    session.page = PAGE_LOCK;
    session.visible = 1;
    for (index = 1; index < argc; ++index) {
        if (strcmp(argv[index], "--help") == 0) {
            usage();
            return 0;
        }
        if (strcmp(argv[index], "--lab-allow-root") == 0)
            session.lab_root = 1;
        else if (strcmp(argv[index], "--applications") == 0 && index + 1 < argc)
            session.applications = argv[++index];
        else if (strcmp(argv[index], "--power-sysfs") == 0 && index + 1 < argc)
            power_directory = argv[++index];
        else {
            usage();
            return 2;
        }
    }
    errno = 0;
    socket_fd = descriptor == NULL ? -1 : strtol(descriptor, &end, 10);
    if (descriptor == NULL || !*descriptor || end == NULL || *end || errno != 0 || socket_fd < 3 ||
        socket_fd > 1048575 || session.display == NULL) {
        fputs("ORCA System UI requires its compositor-owned session descriptor.\n", stderr);
        return 2;
    }
    unsetenv("ORCA_SURFACE_FD");
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    result = orca_surface_adopt((int)socket_fd, &session.surface);
    if (result == 0 && !orca_surface_is_system(session.surface))
        result = -EPERM;
    if (result == 0)
        result = orca_ui_init(&session.ui, orca_surface_graphics(session.surface));
    if (result == 0 && (session.ui.surface.width < 240 || session.ui.surface.height < 360))
        result = -ENOTSUP;
    if (result != 0) {
        fprintf(stderr, "ORCA System UI initialization failed errno=%d\n", -result);
        orca_surface_close(session.surface);
        return 1;
    }
    unavailable(&session.power.snapshot);
    session.power.directory = power_directory;
    result = pthread_mutex_init(&session.power.mutex, NULL);
    if (result != 0) {
        fprintf(stderr, "ORCA power mutex failed errno=%d\n", result);
        orca_surface_close(session.surface);
        return 1;
    }
    result = pthread_cond_init(&session.power.changed, NULL);
    if (result != 0) {
        fprintf(stderr, "ORCA power condition failed errno=%d\n", result);
        pthread_mutex_destroy(&session.power.mutex);
        orca_surface_close(session.surface);
        return 1;
    }
    result = pthread_create(&session.power.thread, NULL, read_power, &session.power);
    if (result != 0) {
        fprintf(stderr, "ORCA power worker failed errno=%d\n", result);
        orca_surface_close(session.surface);
        pthread_cond_destroy(&session.power.changed);
        pthread_mutex_destroy(&session.power.mutex);
        return 1;
    }
    result = orca_surface_set_locked(session.surface, 1);
    printf("ORCA_NATIVE_SYSTEM_UI_PROCESS pid=%ld\n", (long)getpid());
    while (running && result == 0) {
        struct orca_surface_event next;
        int received;
        if (session.application != NULL) {
            struct orca_application_result child;
            result = orca_application_poll(session.application, &child);
            if (result != 0)
                break;
            if (child.state != ORCA_APPLICATION_RUNNING) {
                printf("ORCA_NATIVE_APP_EXIT state=%u code=%d signal=%d\n", child.state,
                       child.exit_code, child.term_signal);
                orca_application_destroy(session.application);
                session.application = NULL;
                session.application_id = NULL;
                session.application_surface = 0;
                last_page = -1;
                result = orca_surface_home(session.surface);
                session.visible = 1;
                if (session.page != PAGE_LOCK)
                    session.page = PAGE_HOME;
            }
        }
        if (session.visible && result == 0) {
            result = render(&session);
            if (result == 0)
                result = orca_surface_present(session.surface);
            if (result == 0 && last_page != (int)session.page) {
                static const char *const names[] = { "locked", "home", "settings" };
                printf("ORCA_NATIVE_SYSTEM_UI frame=%s\n", names[session.page]);
                if (session.page == PAGE_SETTINGS) {
                    const struct orca_power_snapshot *power = &session.rendered_power;
                    printf("ORCA_NATIVE_POWER valid=%u capacity=%d status=%u voltage_mv=%d cycles=%d\n",
                           power->valid, power->capacity_percent, power->status, power->voltage_mv,
                           power->cycle_count);
                }
                fflush(stdout);
                last_page = (int)session.page;
            }
        }
        if (result != 0)
            break;
        received = orca_surface_wait_event(session.surface, &next, 250);
        if (received < 0) {
            result = received;
            break;
        }
        if (received == 1) {
            if (next.type == ORCA_SURFACE_FOCUS && next.value && !session.visible)
                last_page = -1;
            result = event(&session, &next);
        }
    }
    if (session.application != NULL) {
        struct orca_application_result child;
        orca_application_terminate(session.application, 1500, &child);
        orca_application_destroy(session.application);
    }
    pthread_mutex_lock(&session.power.mutex);
    session.power.stopping = 1;
    pthread_cond_signal(&session.power.changed);
    pthread_mutex_unlock(&session.power.mutex);
    pthread_join(session.power.thread, NULL);
    pthread_cond_destroy(&session.power.changed);
    pthread_mutex_destroy(&session.power.mutex);
    orca_surface_close(session.surface);
    if (result != 0)
        fprintf(stderr, "ORCA System UI stopped errno=%d\n", -result);
    return result == 0 ? 0 : 1;
}
