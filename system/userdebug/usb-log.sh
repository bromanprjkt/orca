#!/bin/sh
# Collect bounded diagnostics for ORCA's own CDC ACM protocol service.
set -eu

usb_kernel_log() {
    # Preserve the one-time DT diagnostics even after the ring buffer wraps.
    if [ ! -s "$1/kernel-bindings.log" ]; then
        dmesg | grep -F 'ORCA Topaz' | head -n 32 | cut -c1-200 >"$1/kernel-bindings.log" || :
    fi
    cat "$1/kernel-bindings.log"
    dmesg | grep -Ei 'dwc3|g_serial|udc|pm8941|qcom-pon|topaz-fts|cpufreq|1613000|spmi|simpledrm|adreno|gpu_cc|a630_sqe|a610_zap|59a0000|drm.*(error|fail)|failed to get clocks' |
        grep -vF 'ORCA Topaz' | awk '/remote wakeup not configured/ { if (seen++) next } { print }' |
        tail -n 32 | cut -c1-200 || :
}

usb_log_snapshot() {
    sysfs=$1
    procfs=$2
    state=$3
    printf 'ORCA_USB_LOG_BEGIN\n'
    printf '\nKernel\n'
    cat "$procfs/sys/kernel/osrelease" 2>/dev/null || :
    printf '\nBoot\n'
    cat "$state/boot.log" 2>/dev/null || :
    printf '\nUFS root\n'
    # Never include block device identifiers, mount paths or user data.
    awk '$4 == "/" && $5 == "/" && $(NF-2) == "ext4" {
        split($6, flags, ",")
        if (flags[1] == "ro" || flags[1] == "rw") print "root=ext4", flags[1]
    }' "$procfs/self/mountinfo" 2>/dev/null || :
    for address in 4804000 4807000; do
        for device in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -L "$device/driver" ] || continue
            printf '%s %s\n' "$address" "$(basename "$(readlink -f "$device/driver")")"
        done
    done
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
    printf '\nMobile hardware\n'
    # Counts only. Never export radio identifiers or nearby networks.
    for name in ieee80211 bluetooth wwan remoteproc; do
        count=0
        for device in "$sysfs/class/$name"/*; do
            [ -d "$device" ] && count=$((count + 1))
        done
        printf '%s=%d\n' "$name" "$count"
    done
    for field in sm5602/capacity sm5602/voltage_now topaz-usb/online topaz-usb/status; do
        value=$(cat "$sysfs/class/power_supply/$field" 2>/dev/null) || continue
        case "$field:$value" in
            topaz-usb/status:Charging|topaz-usb/status:Discharging|topaz-usb/status:Full|topaz-usb/status:'Not charging') ;;
            topaz-usb/status:*|*:*[!0-9]*|*:) continue ;;
        esac
        printf '%s=%.12s\n' "$field" "$value"
    done
    printf '\nInput devices\n'
    for device in "$sysfs"/class/input/input*; do
        [ -r "$device/name" ] || continue
        cat "$device/name"
    done
    printf '\nAudio\n'
    cards=0
    for device in "$sysfs"/class/sound/card[0-9]*; do
        [ -d "$device" ] && cards=$((cards + 1))
    done
    printf 'sound_cards=%d\n' "$cards"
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
    printf '\nSystem time\n'
    date -u '+%Y-%m-%dT%H:%M:%SZ'
    if [ -r /var/lib/misc/openrc-shutdowntime ]; then
        printf 'saved_clock_epoch='
        stat -c %Y /var/lib/misc/openrc-shutdowntime
    fi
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
    for address in 5900000 596a000 5990000 59a0000; do
        for node in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -d "$node" ] || continue
            printf '%s ' "$(basename "$node")"
            if [ -L "$node/driver" ]; then basename "$(readlink -f "$node/driver")"
            else printf 'driver unavailable\n'; fi
        done
    done
    printf '\nQt session\n'
    grep -E 'linuxfb|DRM|Keys|GPU|ORCA firmware|ORCA device-local ZAP' "$state/boot.log" 2>/dev/null | tail -n 16 || :
    grep -Ei '^ORCA graphics|EGL|GBM|failed to create|failed to load driver' "$state/gpu-startup.log" 2>/dev/null |
        tail -n 8 | cut -c1-200 || :
    grep -Ei 'DRM|dumb|flip|QPA|No usable|Could not' "$state/drm-startup.log" 2>/dev/null | tail -n 12 || :
    grep -E '^ORCA graphics' "$state/shell.log" 2>/dev/null | head -n 5 | cut -c1-200 || :
    grep -E '^ORCA (frames|device keys|device volume|CPU)' "$state/shell.log" 2>/dev/null | tail -n 12 || :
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
            pm8941_pwrkey|pm8941_resin|gpio-keys|gpio_keys) cat "$device/name" ;;
        esac
    done
    if [ -r "$state/kernel-debug.log" ]; then
        grep -E 'binding rejected' "$state/kernel-debug.log" || :
        grep -E 'ORCA Topaz DT (keys|USB)' "$state/kernel-debug.log" | tail -n 20 || :
        grep -vE 'binding rejected|ORCA Topaz DT ' "$state/kernel-debug.log" | tail -n 8 || :
    fi
    grep -E 'linuxfb|DRM|Keys|GPU' "$state/boot.log" 2>/dev/null | tail -n 4 || :
}

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
if [ -d /sys/kernel/debug ]; then
    mount -t debugfs -o nosuid,nodev,noexec debugfs /sys/kernel/debug 2>/dev/null || :
fi
write_debug_files() {
    debug=/run/orca/debug
    mkdir -p "$debug"
    chmod 755 "$debug"
    {
        printf 'ORCA USB debug protocol 1\n'
        cat /etc/orca-release
        uname -r
        printf 'Uptime '
        cut -d ' ' -f 1 /proc/uptime
        cat /run/orca/device-status
    } >"$debug/status.tmp"
    usb_log_snapshot /sys /proc /run/orca >"$debug/snapshot.tmp"
    cat /run/orca/kernel-debug.log >"$debug/kernel.tmp"
    {
        grep -E '^GPU ' /run/orca/boot.log 2>/dev/null | tail -n 2 || :
        grep -E '^ORCA graphics' /run/orca/gpu-startup.log 2>/dev/null | tail -n 3 || :
        grep -E '^ORCA graphics' /run/orca/shell.log 2>/dev/null | head -n 5 || :
        grep -E '^ORCA (frames|CPU)' /run/orca/shell.log 2>/dev/null | tail -n 16 || :
    } | cut -c1-200 >"$debug/frames.tmp"
    {
        printf 'Input devices\n'
        for input in /sys/class/input/input*; do
            [ -r "$input/name" ] || continue
            cat "$input/name"
            [ ! -r "$input/capabilities/key" ] || cat "$input/capabilities/key"
        done
        printf 'Input IRQ counters\n'
        grep -Ei 'spmi|pm8941|resin|fts|4a88000' /proc/interrupts 2>/dev/null | head -n 32 || :
        grep -E '^ORCA device (keys|volume)' /run/orca/shell.log 2>/dev/null | tail -n 12 || :
    } >"$debug/input.tmp"
    for name in status snapshot kernel frames input; do
        chmod 644 "$debug/$name.tmp"
        mv "$debug/$name.tmp" "$debug/$name"
    done
}
write_status() {
    usb_kernel_log /run/orca >/run/orca/kernel-debug.log
    usb_device_status /sys /run/orca >/run/orca/device-status.tmp
    chmod 644 /run/orca/device-status.tmp
    mv /run/orca/device-status.tmp /run/orca/device-status
}
write_status
write_debug_files
[ "${1:-}" != --status ] || exit 0
pid=''
trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || :' EXIT
trap 'exit 0' INT TERM
while :; do
    write_status
    write_debug_files
    if [ -z "$pid" ] || ! kill -0 "$pid" 2>/dev/null; then
        /sbin/orca-usb-debug >>/run/orca/usb-debug-service.log 2>&1 &
        pid=$!
    fi
    sleep 5
done
