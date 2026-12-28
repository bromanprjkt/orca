#!/bin/sh
# Runs only in the private, RAM-only QEMU guest.
set -eu
grep -qw orca_preview=virt /proc/cmdline
grep -aq linux,dummy-virt /sys/firmware/devicetree/base/compatible
stage="Arsitektur dan kernel"
screen=0
boot_failure() {
    code=$?
    echo "ORCA preview stopped: $stage (exit $code)"
    if [ "$screen" = 1 ]; then
        printf '\n\033[1;31m  GAGAL  %s\033[0m\n  Kode keluar %s\n  Lihat log pada terminal QEMU.\n' "$stage" "$code" >/dev/tty1
    fi
}
trap boot_failure EXIT
[ "$(uname -m)" = aarch64 ]
[ "$(uname -r)" = "$(cat /expected-release)" ]
stage="OpenRC"
[ "$(rc-status --runlevel)" = default ]
echo 'ORCA OpenRC default, starting virtual display'
stage="Modul Linux"
if [ -d /preview/modules ]; then
    for module in /preview/modules/*.ko; do insmod "$module"; done
fi
stage="Layar, input dan media Qt"
for _ in $(seq 1 30); do
    [ -b /dev/vda ] && [ -c /dev/fb0 ] && [ -c /dev/input/event0 ] && break
    sleep 1
done
[ -c /dev/fb0 ]
[ -c /dev/input/event0 ]
[ -c /dev/tty1 ]
screen=1
mkdir -p /run/qt /etc/fonts /run/orca
printf '\033[2J\033[H\n\033[1;36m  O R C A\033[0m\n  Linux %s\n\n' "$(uname -r)" >/dev/tty1
boot_step() {
    printf '  \033[1;36m+\033[0m %s\n' "$1" >/dev/tty1
    printf '%s\n' "$1" >>/run/orca/boot.log
    echo "ORCA boot: $1"
}
boot_step "OpenRC: $(rc-status --runlevel)"
boot_step "Layar: $(cat /sys/class/graphics/fb0/virtual_size)"
boot_step "Input: $(cat /sys/class/input/event0/device/name)"
stage="Memasang SquashFS Qt"
printf '\n  %s ...\n' "$stage" >/dev/tty1
mount -t squashfs -o ro,nodev,nosuid /dev/vda /run/qt
mount --bind /run/qt/usr /usr
mount --bind /run/qt/etc/fonts /etc/fonts
boot_step "SquashFS Qt terpasang"
stage="Izin sesi grafis"
echo "ORCA framebuffer $(cat /sys/class/graphics/fb0/virtual_size)"
echo "ORCA input $(cat /sys/class/input/event0/device/name)"
mkdir -p /tmp/orca/Berkas
cp /etc/os-release /tmp/orca/Berkas/os-release
chown -R nobody:nobody /tmp/orca
chown nobody:nobody /run/orca
chmod 644 /run/orca/boot.log
chmod 700 /tmp/orca /run/orca
# Give the unprivileged Qt process one virtual console, never tty0 or the serial console.
chmod 600 /dev/tty1
chown nobody /dev/fb0 /dev/input/event0 /dev/tty1
export QT_QPA_PLATFORM=linuxfb:fb=/dev/fb0:tty=/dev/tty1 QT_QPA_FB_NO_LIBINPUT=1 QT_QPA_FB_HIDECURSOR=1
export QT_QPA_EVDEV_MOUSE_PARAMETERS=/dev/input/event0:abs:nocompress
export QT_QUICK_BACKEND=software QML_DISABLE_DISK_CACHE=1 QV4_FORCE_INTERPRETER=1
export QT_PLUGIN_PATH=/usr/lib/qt6/plugins QML_IMPORT_PATH=/usr/lib/qt6/qml
export QT_QUICK_CONTROLS_STYLE=Basic XDG_RUNTIME_DIR=/run/orca TZ=Asia/Jakarta
export QT_QPA_PRESERVE_CONSOLE_STATE=1
export XDG_CONFIG_HOME=/tmp/orca XDG_CACHE_HOME=/tmp/orca
set -- --boot --files /tmp/orca/Berkas --database /run/qt/lib/apk/db/installed
if grep -qw orca_preview_net=1 /proc/cmdline; then
    /bin/sh /preview/network &
    set -- "$@" --preview-network
fi
stage="Memulai antarmuka Qt Quick"
boot_step "$stage"
echo 'ORCA starting Qt Quick on linuxfb (tty1). Tunggu beranda di jendela QEMU.'
start-stop-daemon --start --user nobody --no-new-privs --exec /preview/orca-shell -- "$@"
