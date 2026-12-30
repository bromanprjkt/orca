#!/bin/sh
# Periodic diagnostic snapshots over CDC ACM. Never execute USB input.
set -eu

usb_log_snapshot() {
    sysfs=$1
    procfs=$2
    state=$3
    printf 'ORCA_USB_LOG_BEGIN\n'
    printf '\nKernel\n'
    cat "$procfs/sys/kernel/osrelease" 2>/dev/null || :
    printf '\nBoot\n'
    cat "$state/boot.log" 2>/dev/null || :
    printf '\nUSB device controllers\n'
    for device in "$sysfs"/class/udc/*; do
        [ -d "$device" ] || continue
        printf '%s\n' "$(basename "$device")"
        for name in state current_speed maximum_speed; do
            [ -r "$device/$name" ] || continue
            printf '%s=' "$name"
            cat "$device/$name"
        done
    done
    printf '\nInput devices\n'
    for device in "$sysfs"/class/input/input*; do
        [ -r "$device/name" ] || continue
        cat "$device/name"
    done
    printf '\nCPU online\n'
    cat "$sysfs/devices/system/cpu/online" 2>/dev/null || :
    printf '\nCPU frequency policies\n'
    for policy in "$sysfs"/devices/system/cpu/cpufreq/policy*; do
        [ -d "$policy" ] || continue
        printf '%s\n' "$(basename "$policy")"
        for name in affected_cpus scaling_driver scaling_governor scaling_cur_freq cpuinfo_cur_freq; do
            [ -r "$policy/$name" ] || continue
            printf '%s=' "$name"
            cat "$policy/$name"
        done
    done
    printf '\nFramebuffer\n'
    for name in name virtual_size stride bits_per_pixel modes; do
        [ -r "$sysfs/class/graphics/fb0/$name" ] || continue
        printf '%s=' "$name"
        cat "$sysfs/class/graphics/fb0/$name"
    done
    printf '\nDRM interfaces\n'
    for node in "$sysfs"/class/drm/card[0-9] "$sysfs"/class/drm/renderD[0-9]*; do
        [ -d "$node" ] || continue
        printf '%s ' "$(basename "$node")"
        if [ -L "$node/device/driver" ]; then basename "$(readlink -f "$node/device/driver")"
        else printf 'driver unavailable\n'; fi
    done
    printf '\nGraphics driver bindings\n'
    for address in 5900000 5990000 59a0000; do
        for node in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -d "$node" ] || continue
            printf '%s ' "$(basename "$node")"
            if [ -L "$node/driver" ]; then basename "$(readlink -f "$node/driver")"
            else printf 'driver unavailable\n'; fi
        done
    done
    printf '\nQt session\n'
    grep -E '^ORCA (graphics|frames|device keys|CPU)' "$state/session/shell.log" 2>/dev/null | tail -n 12 || :
    printf '\nTouch report counters\n'
    for device in "$sysfs"/bus/i2c/devices/*-0038; do
        [ -r "$device/stats" ] || continue
        cat "$device/stats"
    done
    printf '\nDeferred probes\n'
    cat "$sysfs/kernel/debug/devices_deferred" 2>/dev/null || :
    printf 'ORCA_USB_LOG_END\n'
}

usb_device_status() {
    sysfs=$1
    state=$2
    printf 'Diagnostik USB dan tombol\n'
    for address in 4ef8800 4e00000 1613000 1c40000; do
        for device in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -d "$device" ] || continue
            printf '%s ' "$(basename "$device")"
            if [ -L "$device/driver" ]; then basename "$(readlink -f "$device/driver")"
            else printf 'driver belum terikat\n'; fi
        done
    done
    found=0
    for device in "$sysfs"/class/udc/*; do
        [ -r "$device/state" ] || continue
        found=1
        printf 'UDC '
        cat "$device/state"
    done
    [ "$found" = 1 ] || printf 'UDC belum tersedia\n'
    for device in "$sysfs"/class/input/input*; do
        [ -r "$device/name" ] || continue
        case $(cat "$device/name") in
            pm8941_pwrkey|pm8941_resin|gpio-keys) cat "$device/name" ;;
        esac
    done
    if [ -r "$state/kernel-debug.log" ]; then tail -n 8 "$state/kernel-debug.log"; fi
}

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
if [ -d /sys/kernel/debug ]; then
    mount -t debugfs -o nosuid,nodev,noexec debugfs /sys/kernel/debug 2>/dev/null || :
fi
write_status() {
    dmesg | grep -Ei 'ORCA Topaz (USB|key)|dwc3|g_serial|[Uu][Dd][Cc]|pm8941|1613000|spmi.*(error|fail)|failed to get clocks' |
        tail -n 12 | cut -c1-200 >/run/orca/kernel-debug.log || :
    usb_device_status /sys /run/orca >/run/orca/device-status.tmp
    chmod 644 /run/orca/device-status.tmp
    mv /run/orca/device-status.tmp /run/orca/device-status
}
write_status
[ "${1:-}" != --status ] || exit 0
for second in $(seq 0 30); do
    [ ! -c /dev/ttyGS0 ] || break
    [ "$second" = 30 ] || sleep 1
done
if [ ! -c /dev/ttyGS0 ]; then
    printf 'USB log port unavailable\n' >>/run/orca/boot.log
    write_status
    exit 1
fi
while :; do
    write_status
    {
        usb_log_snapshot /sys /proc /run/orca
        printf '\nORCA_KERNEL_LOG_BEGIN\n'
        dmesg
        printf 'ORCA_KERNEL_LOG_END\n'
    } >/run/orca/usb-debug.log
    # A disconnected host may block this process. Boot never waits for it.
    cat /run/orca/usb-debug.log >/dev/ttyGS0 || :
    sleep 15
done
