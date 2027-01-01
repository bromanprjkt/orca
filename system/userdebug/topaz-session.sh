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
    # Preserve diagnostics without writing into the USB protocol stream.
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
stage='UFS root'
[ "$(cat /etc/orca-profile)" = topaz-userdebug ]
grep -Eq '^[^ ]+ / ext4 rw(,| )' /proc/mounts || exit 1
log 'Topaz | userdebug | ext4'
log "CPU online $(cat /sys/devices/system/cpu/online)"
stage='USB diagnostics'
/bin/sh /sbin/orca-usb-log &
log 'USB diagnostics started'
stage='Device firmware'
if [ -x /sbin/orca-device-firmware ]; then
    log 'Device firmware discovery started'
    if /bin/busybox timeout -s TERM -k 2 20 /bin/sh /sbin/orca-device-firmware >>/run/orca/boot.log 2>&1; then
        log 'Device firmware discovery complete'
    else
        result=$?
        log "Device firmware discovery unavailable (exit $result), continuing boot"
    fi
fi
if [ -x /sbin/orca-radio-firmware ]; then
    # Firmware validation and modem startup must not hold the graphical session.
    (
        trap - EXIT
        if /bin/busybox timeout -s TERM -k 2 30 /bin/sh /sbin/orca-radio-firmware discover >>/run/orca/boot.log 2>&1; then
            log 'Radio firmware discovery complete'
            if /bin/busybox timeout -s TERM -k 2 45 /bin/sh /sbin/orca-radio-firmware start-modem >>/run/orca/boot.log 2>&1; then
                log 'Modem remoteproc running, network registration unverified'
            else
                result=$?
                log "Modem startup unavailable (exit $result)"
            fi
        else
            result=$?
            log "Radio firmware discovery unavailable (exit $result)"
        fi
    ) &
fi
find_keys() {
    ORCA_KEY_DEVICES=''
    for event in /sys/class/input/event*; do
        [ -r "$event/device/name" ] || continue
        case $(cat "$event/device/name") in
            pm8941_pwrkey|pm8941_resin|gpio-keys|gpio_keys) ;;
            *) continue ;;
        esac
        device=/dev/input/$(basename "$event")
        [ -c "$device" ] || continue
        chmod 600 "$device"
        chown orca "$device"
        ORCA_KEY_DEVICES=${ORCA_KEY_DEVICES:+$ORCA_KEY_DEVICES:}$device
    done
    export ORCA_KEY_DEVICES
}
if [ ! -x /opt/orca/bin/orca-shell ]; then
    log 'Console session ready'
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
    find_keys
    keys=$(printf '%s' "$ORCA_KEY_DEVICES" | tr ':' '\n' | grep -c '^/dev/input/event' || :)
    if [ -c /dev/fb0 ] && [ -c /dev/tty1 ] && [ -n "$touch" ] && [ "$keys" -ge 3 ]; then break; fi
    [ "$second" = 15 ] || sleep 1
done
stage='Framebuffer fb0 and tty1'
[ -c /dev/fb0 ] && [ -c /dev/tty1 ] || exit 1
size=$(cat /sys/class/graphics/fb0/virtual_size)
log "fb0 $size"
[ "$size" = 1080,2400 ] || exit 1
# Map the native panel to 360 x 800 logical pixels.
export QT_SCALE_FACTOR=3
log "Keys $keys event devices"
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
    chown orca "$touch"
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
chmod 600 /dev/tty1 /dev/fb0
chown orca /dev/tty1 /dev/fb0
# Only the runtime directory and diagnostics are ephemeral. Never open logs
# as root below the persistent home owned by the shell account.
mkdir -m 700 /run/orca/session
chown orca:orca /run/orca/session
export HOME=/home/orca XDG_RUNTIME_DIR=/run/orca/session
export WAYLAND_DISPLAY=orca-0 XDG_SESSION_TYPE=wayland ORCA_WINDOW_SYSTEM=wayland
[ "$(stat -c '%u:%g:%a' "$HOME")" = 1000:1000:700 ] && [ ! -L "$HOME" ] || exit 1
export LANG=C.UTF-8
export XDG_CONFIG_HOME="$HOME/.config" XDG_CACHE_HOME="$XDG_RUNTIME_DIR"
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0:tty=/dev/tty1 QT_QPA_FB_NO_LIBINPUT=1 QT_QPA_FB_HIDECURSOR=1
export QT_QUICK_BACKEND=software QSG_RENDER_LOOP=basic QML_DISABLE_DISK_CACHE=1
export ORCA_DISPLAY_BACKEND=fbdev
# The shmem fbdev emulation batches mmap damage at HZ/20. Linuxfb's
# upstream DRM backend presents complete dumb buffers through KMS instead.
# Keep ABL's fixed mode and let simpledrm perform the format conversion.
for card in /sys/class/drm/card[0-9]; do
    [ -L "$card/device/driver" ] || continue
    [ "$(basename "$(readlink -f "$card/device/driver")")" = simple-framebuffer ] || continue
    device=/dev/dri/$(basename "$card")
    [ -c "$device" ] || continue
    chmod 600 "$device"
    chown orca "$device"
    printf '{"device":"%s"}\n' "$device" >/run/orca/kms.json
    chmod 644 /run/orca/kms.json
    export QT_QPA_EGLFS_KMS_CONFIG=/run/orca/kms.json QT_QPA_FB_DRM=1
    export ORCA_DISPLAY_BACKEND=drm-dumb
    kms_card=$device
    break
done
export QT_PLUGIN_PATH=/opt/orca/lib/qt6/plugins QML_IMPORT_PATH=/opt/orca/lib/qt6/qml
export QT_QUICK_CONTROLS_STYLE=Basic FONTCONFIG_FILE=/opt/orca/fonts.conf ICU_DATA=/opt/orca/icu
# Preserve the full boot log while keeping console text off the active UI.
restore_console=1
dmesg -n 1
run_shell() {
    start-stop-daemon --start --user orca --no-new-privs --exec /opt/orca/lib/ld-musl-aarch64.so.1 -- \
    --library-path /opt/orca/lib /opt/orca/bin/orca-shell --boot --terminal --performance-cores --wayland-server --files "$HOME/Berkas" \
    >"/run/orca/shell.log" 2>&1
}
find_adreno() {
    [ "$ORCA_DISPLAY_BACKEND" = drm-dumb ] || { log 'GPU unavailable: simpledrm missing'; return 1; }
    for firmware in /lib/firmware/qcom/a630_sqe.fw /lib/firmware/qcom/xiaomi/topaz/a610_zap.mdt; do
        [ -s "$firmware" ] || { log "GPU unavailable: missing $(basename "$firmware")"; return 1; }
    done
    for node in /sys/class/drm/renderD[0-9][0-9][0-9]; do
        [ -L "$node/device/driver" ] || continue
        [ "$(basename "$(readlink -f "$node/device/driver")")" = adreno ] || continue
        case $(basename "$(readlink -f "$node/device")") in
            5900000.*) ;;
            *) continue ;;
        esac
        render=/dev/dri/$(basename "$node")
        [ -c "$render" ] || continue
        return 0
    done
    log 'GPU unavailable: no Adreno render node at 5900000'
    return 1
}
# Keep the entire graphics environment local so linuxfb can restart unchanged.
run_adreno() (
    # A render node is not a display controller. Qt renders headless on MSM.
    # The shell presents via DMA-BUF on the separate simpledrm card.
    unset QT_QUICK_BACKEND QT_QPA_FB_DRM
    export ORCA_KMS_CARD="$kms_card"
    export QT_QPA_PLATFORM=eglfs QT_QPA_EGLFS_INTEGRATION=eglfs_kms
    export QT_QPA_EGLFS_HIDECURSOR=1 QT_QPA_EGLFS_NO_LIBINPUT=1
    export QT_QPA_EGLFS_KMS_CONFIG=/run/orca/adreno.json
    export QSG_RHI_BACKEND=opengl QSG_RENDER_LOOP=threaded
    export QT_WAYLAND_CLIENT_BUFFER_INTEGRATION=linux-dmabuf-v1
    export GBM_BACKENDS_PATH=/opt/orca/lib/gbm LIBGL_DRIVERS_PATH=/opt/orca/lib/dri
    export GBM_BACKEND=dri
    ORCA_DISPLAY_BACKEND=adreno-simpledrm run_shell
)
if find_adreno; then
    printf '{"device":"%s","headless":"1080x2400","hwcursor":false}\n' "$render" >/run/orca/adreno.json
    chmod 644 /run/orca/adreno.json
    chmod 600 "$render"
    chown orca "$render"
    log "GPU candidate | eglfs | $render | $kms_card"
    if run_adreno; then
        chown root "$render"
        dmesg -n 7
        trap - EXIT
        log 'Qt session ended'
        exit 0
    fi
    chown root "$render" || :
    cp /run/orca/shell.log /run/orca/gpu-startup.log
    log 'GPU session failed, falling back to linuxfb'
fi
log "Qt Quick | linuxfb | $ORCA_DISPLAY_BACKEND"
if ! run_shell; then
    if [ "$ORCA_DISPLAY_BACKEND" = drm-dumb ]; then
        cp "/run/orca/shell.log" /run/orca/drm-startup.log
        log 'DRM session failed, falling back to fbdev'
        unset QT_QPA_FB_DRM QT_QPA_EGLFS_KMS_CONFIG
        export ORCA_DISPLAY_BACKEND=fbdev
        run_shell
    else
        exit 1
    fi
fi
dmesg -n 7
restore_console=0
trap - EXIT
log 'Qt session ended'
