#include <orca/power.h>
#include <stddef.h>
#include <stdio.h>

_Static_assert(ORCA_POWER_API_VERSION == 1u, "power API version");
_Static_assert(sizeof(struct orca_power_snapshot) == 28, "snapshot size");
_Static_assert(_Alignof(struct orca_power_snapshot) == 4, "snapshot alignment");
_Static_assert(offsetof(struct orca_power_snapshot, api_version) == 0, "API offset");
_Static_assert(offsetof(struct orca_power_snapshot, state) == 4, "state offset");
_Static_assert(offsetof(struct orca_power_snapshot, valid) == 8, "valid offset");
_Static_assert(offsetof(struct orca_power_snapshot, status) == 12, "status offset");
_Static_assert(offsetof(struct orca_power_snapshot, capacity_percent) == 16, "capacity offset");
_Static_assert(offsetof(struct orca_power_snapshot, voltage_mv) == 20, "voltage offset");
_Static_assert(offsetof(struct orca_power_snapshot, cycle_count) == 24, "cycles offset");
_Static_assert(ORCA_POWER_ABSENT == 0 && ORCA_POWER_SINGLE_BATTERY == 1
               && ORCA_POWER_AMBIGUOUS == 2, "power states");
_Static_assert(ORCA_CHARGE_UNKNOWN == 0 && ORCA_CHARGE_CHARGING == 1
               && ORCA_CHARGE_FULL == 2 && ORCA_CHARGE_DISCHARGING == 3
               && ORCA_CHARGE_NOT_CHARGING == 4, "charge status");
_Static_assert(ORCA_POWER_CAPACITY == 1 && ORCA_POWER_VOLTAGE == 2
               && ORCA_POWER_CYCLES == 4 && ORCA_POWER_STATUS == 8, "valid fields");

int main(int argc, char **argv)
{
    struct orca_power_snapshot snapshot;
    int result;
    if (argc != 2) return 2;
    result = orca_power_read(argv[1], &snapshot);
    printf("%d %u %u %u %u %d %d %d\n", result, snapshot.api_version,
           snapshot.state, snapshot.valid, snapshot.status, snapshot.capacity_percent,
           snapshot.voltage_mv, snapshot.cycle_count);
    return 0;
}
