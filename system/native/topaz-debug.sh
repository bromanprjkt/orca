#!/bin/sh
# Development-only CDC ACM diagnostics. No shell or arbitrary command endpoint.
set -eu
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
umask 077
[ "$(id -u)" = 0 ] && [ "$(uname -m)" = aarch64 ]
[ "$(cat /etc/orca-profile)" = topaz-native ]
/usr/libexec/orca/topaz-session --requested
. /usr/libexec/orca/usb-log --library

# The verified native init has already checked the UFS root before OpenRC.
# Refuse pre-existing user-controlled directories before starting the worker.
for path in /run/orca /run/orca/debug; do
    [ ! -L "$path" ]
    if [ -e "$path" ]; then
        [ -d "$path" ] && [ "$(stat -c %u "$path")" = 0 ]
        case "$(stat -c %a "$path")" in 700|711|755) ;; *) exit 1 ;; esac
    else
        mkdir -m 0700 "$path"
    fi
done
chmod 0711 /run/orca
chmod 0755 /run/orca/debug
printf '%s\n' 'ORCA source-built native Topaz' 'renderer=CPU backend=fbdev' > /run/orca/boot.log

write_status() {
    usb_kernel_log /run/orca > /run/orca/kernel-debug.log
    usb_device_status /sys /run/orca > /run/orca/device-status
    grep -E '^ORCA_NATIVE_(TOPAZ_(PROCESS_STARTED|REJECT)|SYSTEM_UI |APP_(READY|EXIT|LAUNCH_FAILED)|TERMINAL_EXIT)' \
        /run/orca-native-ui.log 2>/dev/null | tail -n 16 | cut -c1-200 > /run/orca/native.log || :
}

write_debug_files() {
    debug=/run/orca/debug
    {
        printf 'ORCA USB debug protocol 1\n'
        sed -n 's/^BUILD_ID=//p' /etc/os-release
        uname -r
        printf 'Uptime '
        cut -d ' ' -f 1 /proc/uptime
        cat /run/orca/device-status
    } > "$debug/status.tmp"
    usb_log_snapshot /sys /proc /run/orca > "$debug/snapshot.tmp"
    cat /run/orca/kernel-debug.log > "$debug/kernel.tmp"
    printf 'ORCA native compositor renderer=CPU backend=fbdev\nFrame timing not measured\n' > "$debug/frames.tmp"
    {
        printf 'Input devices\n'
        for device in /sys/class/input/input*; do
            [ ! -r "$device/name" ] || cat "$device/name"
        done
    } > "$debug/input.tmp"
    for name in status snapshot kernel frames input; do
        chmod 0644 "$debug/$name.tmp"
        mv "$debug/$name.tmp" "$debug/$name"
    done
}

write_status
write_debug_files
usb_debug_service /run/orca /usr/libexec/orca/usb-debug
