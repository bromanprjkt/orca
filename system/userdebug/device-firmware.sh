#!/bin/sh
# Use only the GPU shader already installed on this device. Never modify modem.
set -eu

find_firmware_partition() {
    sysfs=$1
    suffix=$2
    found=''
    for node in "$sysfs"/class/block/sd*; do
        [ -f "$node/partition" ] && [ -f "$node/uevent" ] || continue
        grep -qx "PARTNAME=modem$suffix" "$node/uevent" || continue
        case $(readlink -f "$node") in
            "$sysfs"/devices/*/4804000.*/host*/target*/*/block/sd*/sd*) ;;
            *) return 1 ;;
        esac
        [ -z "$found" ] || return 1
        found=$(basename "$node")
    done
    [ -n "$found" ] && echo "$found"
}

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
target=/run/orca/device-firmware
mkdir -m 700 "$target"
for suffix in _a _b; do
    partition=$(find_firmware_partition /sys "$suffix") || continue
    device=/dev/$partition
    [ -b "$device" ] || continue
    mount -t vfat -o ro,nosuid,nodev,noexec,fmask=077,dmask=077 "$device" "$target" || continue
    if [ -f "$target/image/a610_zap.mdt" ] && [ ! -L "$target/image/a610_zap.mdt" ]; then
        size=$(stat -c %s "$target/image/a610_zap.mdt")
        if [ "$size" -gt 0 ] && [ "$size" -le 1048576 ]; then
            echo "ORCA device-local ZAP available, modem mounted read-only"
            exit 0
        fi
    fi
    umount "$target" || exit 1
done
rmdir "$target"
echo "ORCA device-local ZAP unavailable, GPU firmware remains incomplete" >&2
exit 1
