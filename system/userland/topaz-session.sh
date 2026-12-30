#!/bin/sh
# BusyBox init starts this once, after the three OpenRC runlevels.
set -eu
[ "$PPID" = 1 ] && [ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] || exit 1
stage=OpenRC
restore_console=0
session_exit() {
    result=$?
    [ "$restore_console" = 0 ] || dmesg -n 7 || :
    printf 'ORCA halted at %s (exit %s)\n' "$stage" "$result"
}
trap session_exit EXIT
[ "$(uname -m)" = aarch64 ]
[ "$(uname -r)" = "$(cat /etc/orca-topaz)" ]
[ "$(rc-status --runlevel)" = default ]
for service in devfs sysfs hostname; do rc-service "$service" status >/dev/null; done
mkdir -m 755 /run/orca
log() {
    printf 'ORCA %s\n' "$1"
    printf '%s\n' "$1" >>/run/orca/boot.log
    # ttyGS0 receives kernel-console messages in the diagnostic RAM profile.
    if [ -c /dev/kmsg ]; then printf '<6>ORCA session %s\n' "$1" >/dev/kmsg || :; fi
}
log "$(cat /etc/orca-release) | $(uname -r) | OpenRC default"
stage='Topaz device tree'
dt=/sys/firmware/devicetree/base
# Check big-endian Khaje 518 and Topaz board IDs before granting device access.
[ -f "$dt/qcom,msm-id" ] && [ -f "$dt/qcom,board-id" ] || exit 1
msm=$(od -An -tx1 -v "$dt/qcom,msm-id" | tr -d ' \n')
# The reference base DT also lists KhajeIoT. Keep the observed 518 revision mandatory.
case $msm in
    0000020600010000|00000206000100000000024a00010000|0000024a000100000000020600010000) ;;
    *) exit 1 ;;
esac
[ "$(od -An -tx1 -v "$dt/qcom,board-id" | tr -d ' \n')" = 0003002200000000 ]
tr '\000' '\n' <"$dt/compatible" | grep -qx 'qcom,khaje'
# ST21 is a board discriminator. It does not need an NFC driver in this session.
stage='Topaz NFC wiring'
nfc=0
for node in "$dt"/soc/*/i2c@4a90000/*@8 "$dt"/soc/*/i2c@4a90000/*@08; do
    [ -f "$node/compatible" ] && [ -f "$node/reg" ] || continue
    tr '\000' '\n' <"$node/compatible" | grep -qx 'st,st21nfc' || continue
    [ "$(od -An -tx1 -v "$node/reg" | tr -d ' \n')" = 00000008 ] || exit 1
    nfc=$((nfc + 1))
done
[ "$nfc" = 1 ]
stage='RAM profile'
[ ! -d /sys/class/block ]
zcat /proc/config.gz | grep -qx '# CONFIG_BLOCK is not set'
log 'Topaz | RAM'
log "CPU online $(cat /sys/devices/system/cpu/online)"
export ORCA_KEY_DEVICES=''
for event in /sys/class/input/event*; do
    [ -r "$event/device/name" ] || continue
    case $(cat "$event/device/name") in
        pm8941_pwrkey|pm8941_resin|gpio-keys) ;;
        *) continue ;;
    esac
    device=/dev/input/$(basename "$event")
    [ -c "$device" ] || continue
    chmod 600 "$device"
    chown nobody "$device"
    ORCA_KEY_DEVICES=${ORCA_KEY_DEVICES:+$ORCA_KEY_DEVICES:}$device
    log "Key $(cat "$event/device/name")"
done
if [ ! -x /opt/orca/bin/orca-shell ]; then
    log 'Console session ready'
    /bin/sh /sbin/orca-usb-log &
    trap - EXIT
    exit 0
fi
find_touch() {
    touch=''
    for bus in /sys/bus/i2c/devices/*-0038; do
        [ -L "$bus/of_node" ] && [ -L "$bus/driver" ] || continue
        case $(readlink -f "$bus/of_node") in
            "$dt"/soc/*/i2c@4a88000/*@38) ;;
            *) continue ;;
        esac
        case $(readlink -f "$bus/driver") in
            /sys/bus/i2c/drivers/topaz-fts|/sys/bus/i2c/drivers/edt_ft5x06) ;;
            *) continue ;;
        esac
        for event in "$bus"/input/input*/event*; do
            device=/dev/input/$(basename "$event")
            [ -c "$device" ] || continue
            [ -z "$touch" ] || exit 1
            touch=$device
        done
    done
}
stage='Framebuffer and touch'
# An input class can exist before the touchscreen finishes probing.
for second in $(seq 0 15); do
    find_touch
    if [ -c /dev/fb0 ] && [ -c /dev/tty1 ] && [ -n "$touch" ]; then break; fi
    [ "$second" = 15 ] || sleep 1
done
stage='Framebuffer fb0 and tty1'
[ -c /dev/fb0 ] && [ -c /dev/tty1 ] || exit 1
size=$(cat /sys/class/graphics/fb0/virtual_size)
log "fb0 $size"
[ "$size" = 1080,2400 ] || exit 1
# Map the native panel to 360 x 800 logical pixels.
export QT_SCALE_FACTOR=3
stage='Touch permissions'
driver_status() {
    for device in /sys/bus/platform/devices/"$1".*; do
        [ -d "$device" ] || continue
        if [ -L "$device/driver" ]; then basename "$(readlink -f "$device/driver")"
        else printf 'belum terikat\n'; fi
        return
    done
    printf 'belum ditemukan\n'
}
if [ -n "$touch" ]; then
    chmod 600 "$touch"
    chown nobody "$touch"
    export QT_QPA_EVDEV_TOUCHSCREEN_PARAMETERS="$touch"
    log "Touch $touch"
else
    log 'Touch unavailable'
    {
        printf 'Touchscreen belum tersedia\n'
        printf 'TLMM %s\n' "$(driver_status 400000)"
        printf 'GCC %s\n' "$(driver_status 1400000)"
        printf 'QUP %s\n' "$(driver_status 4ac0000)"
        printf 'I2C SE2 %s\n' "$(driver_status 4a88000)"
    } >/run/orca/input-status
fi
# Keep the short, non-identifying driver messages available in About phone.
dmesg | grep -E 'ORCA Topaz|topaz-fts|gcc-khaje|geni_se_qup|4a88000[.]i2c|FTS firmware' |
    tail -n 12 >>/run/orca/boot.log || :
if [ -f /run/orca/input-status ]; then
    grep -Ei 'error|fail|invalid|defer|Err getting' /run/orca/boot.log |
        tail -n 2 | cut -c1-128 >>/run/orca/input-status || :
fi
stage='Qt Quick'
/bin/sh /sbin/orca-usb-log --status
/bin/sh /sbin/orca-usb-log &
chmod 600 /dev/tty1 /dev/fb0
chown nobody /dev/tty1 /dev/fb0
mkdir -m 700 /run/orca/session /run/orca/session/Berkas
chown nobody:nobody /run/orca/session /run/orca/session/Berkas
export HOME=/run/orca/session XDG_RUNTIME_DIR=/run/orca/session
export LANG=C.UTF-8
export XDG_CONFIG_HOME="$HOME" XDG_CACHE_HOME="$HOME"
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0:tty=/dev/tty1 QT_QPA_FB_NO_LIBINPUT=1 QT_QPA_FB_HIDECURSOR=1
export QT_QUICK_BACKEND=software QSG_RENDER_LOOP=basic QML_DISABLE_DISK_CACHE=1
export QT_PLUGIN_PATH=/opt/orca/lib/qt6/plugins QML_IMPORT_PATH=/opt/orca/lib/qt6/qml
export QT_QUICK_CONTROLS_STYLE=Basic FONTCONFIG_FILE=/opt/orca/fonts.conf ICU_DATA=/opt/orca/icu
log 'Qt Quick | linuxfb'
# Preserve the full boot log while keeping console text off the active UI.
restore_console=1
dmesg -n 1
start-stop-daemon --start --user nobody --no-new-privs --exec /opt/orca/lib/ld-musl-aarch64.so.1 -- \
    --library-path /opt/orca/lib /opt/orca/bin/orca-shell --boot --performance-cores --files "$HOME/Berkas" \
    >"$HOME/shell.log" 2>&1
dmesg -n 7
restore_console=0
trap - EXIT
log 'Qt session ended'
