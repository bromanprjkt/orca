#include "../../framework/include/orca/power.h"
#include <stdio.h>
#include <string.h>

static void field(const char *name, int value)
{
    if (value < 0) printf("%s=unknown\n", name);
    else printf("%s=%d\n", name, value);
}

int main(int argc, char **argv)
{
    struct orca_power_snapshot snapshot;
    const char *directory = "/sys/class/power_supply";
    int result;
    static const char *const states[] = {"absent", "single-battery", "ambiguous"};
    static const char *const statuses[] = {"unknown", "charging", "full", "discharging", "not-charging"};
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("Usage: orca-power [--sysfs DIRECTORY]");
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--sysfs") == 0) directory = argv[2];
    else if (argc != 1) {
        fputs("Usage: orca-power [--sysfs DIRECTORY]\n", stderr);
        return 2;
    }
    result = orca_power_read(directory, &snapshot);
    if (result != 0) {
        fprintf(stderr, "ORCA power inventory failed (errno %d)\n", -result);
        return 1;
    }
    printf("api_version=%u\nstate=%s\nstatus=%s\n", snapshot.api_version,
           states[snapshot.state], statuses[snapshot.status]);
    field("capacity_percent", snapshot.capacity_percent);
    field("voltage_mv", snapshot.voltage_mv);
    field("cycle_count", snapshot.cycle_count);
    return 0;
}
