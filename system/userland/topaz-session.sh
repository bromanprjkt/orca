#!/bin/sh
# BusyBox init starts this once, after the three OpenRC runlevels.
set -eu
[ "$PPID" = 1 ] && [ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] || exit 1
stage=OpenRC
trap 'printf "ORCA halted at %s (exit %s)\n" "$stage" "$?"' EXIT
[ "$(uname -m)" = aarch64 ]
[ "$(uname -r)" = "$(cat /etc/orca-topaz)" ]
[ "$(rc-status --runlevel)" = default ]
for service in devfs sysfs hostname; do rc-service "$service" status >/dev/null; done
mkdir -m 755 /run/orca
log() {
    printf 'ORCA %s\n' "$1"
    printf '%s\n' "$1" >>/run/orca/boot.log
}
log "$(cat /etc/orca-release) | $(uname -r) | OpenRC default"
stage='Topaz device tree'
dt=/sys/firmware/devicetree/base
# Check big-endian Khaje 518 and Topaz board IDs before granting device access.
[ -f "$dt/qcom,msm-id" ] && [ -f "$dt/qcom,board-id" ] || exit 1
[ "$(od -An -tx1 -v "$dt/qcom,msm-id" | tr -d ' \n')" = 0000020600010000 ]
[ "$(od -An -tx1 -v "$dt/qcom,board-id" | tr -d ' \n')" = 0003002200000000 ]
tr '\000' '\n' <"$dt/compatible" | grep -qx 'qcom,khaje'
stage='RAM profile'
[ ! -d /sys/class/block ]
zcat /proc/config.gz | grep -qx '# CONFIG_BLOCK is not set'
log 'Topaz | RAM'
if [ ! -x /opt/orca/bin/orca-shell ]; then
    log 'Console session ready'
    trap - EXIT
    exit 0
fi
stage='Framebuffer and touch'
for _ in $(seq 1 15); do
    [ -c /dev/fb0 ] && [ -c /dev/tty1 ] && [ -d /sys/class/input ] && break
    sleep 1
done
[ -c /dev/fb0 ] && [ -c /dev/tty1 ] || exit 1
log "fb0 $(cat /sys/class/graphics/fb0/virtual_size)"
# Limit input to the touchscreen's controller and I2C address.
touch=''
for bus in /sys/bus/i2c/devices/*-0038; do
    [ -L "$bus/of_node" ] || continue
    case $(readlink -f "$bus/of_node") in
        */i2c@4a88000/*@38) ;;
        *) continue ;;
    esac
    for event in "$bus"/input/input*/event*; do
        device=/dev/input/$(basename "$event")
        [ -c "$device" ] || continue
        [ -z "$touch" ] || exit 1
        touch=$device
    done
done
if [ -n "$touch" ]; then
    chmod 600 "$touch"
    chown nobody "$touch"
    export QT_QPA_EVDEV_TOUCHSCREEN_PARAMETERS="$touch"
    log "Touch $touch"
else
    export QT_QPA_FB_DISABLE_INPUT=1
    log 'Touch unavailable'
fi
stage='Qt Quick'
chmod 600 /dev/tty1 /dev/fb0
chown nobody /dev/tty1 /dev/fb0
mkdir -m 700 /run/orca/session /run/orca/session/Berkas
chown nobody:nobody /run/orca/session /run/orca/session/Berkas
export HOME=/run/orca/session XDG_RUNTIME_DIR=/run/orca/session
export XDG_CONFIG_HOME="$HOME" XDG_CACHE_HOME="$HOME"
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0:tty=/dev/tty1 QT_QPA_FB_NO_LIBINPUT=1 QT_QPA_FB_HIDECURSOR=1
export QT_QUICK_BACKEND=software QML_DISABLE_DISK_CACHE=1 QV4_FORCE_INTERPRETER=1
export QT_PLUGIN_PATH=/opt/orca/lib/qt6/plugins QML_IMPORT_PATH=/opt/orca/lib/qt6/qml
export QT_QUICK_CONTROLS_STYLE=Basic FONTCONFIG_FILE=/opt/orca/fonts.conf ICU_DATA=/opt/orca/icu
log 'Qt Quick | linuxfb'
start-stop-daemon --start --user nobody --no-new-privs --exec /opt/orca/lib/ld-musl-aarch64.so.1 -- \
    --library-path /opt/orca/lib /opt/orca/bin/orca-shell --boot --files "$HOME/Berkas"
trap - EXIT
log 'Qt session ended'
