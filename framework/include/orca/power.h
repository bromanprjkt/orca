#ifndef ORCA_POWER_H
#define ORCA_POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Experimental native interface. Increment the version for incompatible changes. */
#define ORCA_POWER_API_VERSION 1u

enum orca_power_state {
    ORCA_POWER_ABSENT,
    ORCA_POWER_SINGLE_BATTERY,
    ORCA_POWER_AMBIGUOUS
};

enum orca_charge_status {
    ORCA_CHARGE_UNKNOWN,
    ORCA_CHARGE_CHARGING,
    ORCA_CHARGE_FULL,
    ORCA_CHARGE_DISCHARGING,
    ORCA_CHARGE_NOT_CHARGING
};

enum orca_power_field {
    ORCA_POWER_CAPACITY = 1u << 0,
    ORCA_POWER_VOLTAGE = 1u << 1,
    ORCA_POWER_CYCLES = 1u << 2,
    ORCA_POWER_STATUS = 1u << 3
};

struct orca_power_snapshot {
    uint32_t api_version;
    uint32_t state;
    uint32_t valid;
    uint32_t status;
    int32_t capacity_percent;
    int32_t voltage_mv;
    int32_t cycle_count;
};

/* Read-only, synchronous Linux power_supply access. Run outside the UI thread.
 * The caller owns supply_directory, normally /sys/class/power_supply. Sysfs
 * class entries are symlinks and are followed. Attributes are regular files.
 * Returns zero for a completed inventory, including absent or ambiguous packs,
 * or a negative errno. Invalid fields remain -1 and never become estimated data.
 */
int orca_power_read(const char *supply_directory, struct orca_power_snapshot *out);

#ifdef __cplusplus
}
#endif
#endif
