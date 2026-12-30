#!/bin/sh
# One boot snapshot over CDC ACM. Never execute commands received from USB.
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
    printf '\nTouch report counters\n'
    for device in "$sysfs"/bus/i2c/devices/*-0038; do
        [ -r "$device/stats" ] || continue
        cat "$device/stats"
    done
    printf '\nDeferred probes\n'
    cat "$sysfs/kernel/debug/devices_deferred" 2>/dev/null || :
    printf 'ORCA_USB_LOG_END\n'
}

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
for second in $(seq 0 30); do
    [ ! -c /dev/ttyGS0 ] || break
    [ "$second" = 30 ] || sleep 1
done
if [ ! -c /dev/ttyGS0 ]; then
    printf 'USB log port unavailable\n' >>/run/orca/boot.log
    exit 1
fi
if [ -d /sys/kernel/debug ]; then
    mount -t debugfs -o nosuid,nodev,noexec debugfs /sys/kernel/debug 2>/dev/null || :
fi
{
    usb_log_snapshot /sys /proc /run/orca
    printf '\nORCA_KERNEL_LOG_BEGIN\n'
    dmesg
    printf 'ORCA_KERNEL_LOG_END\n'
} >/run/orca/usb-debug.log
# A disconnected host may block this background process. Boot never waits for it.
cat /run/orca/usb-debug.log >/dev/ttyGS0
