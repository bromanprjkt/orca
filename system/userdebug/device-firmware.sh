#!/bin/sh
# Use only the GPU shader already installed on this device. Never modify modem.
set -eu

find_ufs_partition() {
    sysfs=$1
    label=$2
    found=''
    for node in "$sysfs"/class/block/sd*; do
        [ -f "$node/partition" ] && [ -f "$node/uevent" ] || continue
        grep -qx "PARTNAME=$label" "$node/uevent" || continue
        case $(readlink -f "$node") in
            "$sysfs"/devices/*/4804000.*/host*/target*/*/block/sd*/sd*) ;;
            *) return 1 ;;
        esac
        [ -z "$found" ] || return 1
        found=$(basename "$node")
    done
    [ -n "$found" ] && echo "$found"
}

find_firmware_partition() {
    find_ufs_partition "$1" "modem$2"
}

firmware_tool() {
    executable=$1
    shift
    if [ "$executable" = dmsetup ]; then
        # The private tool bundle has no device-mapper udev notification rules.
        set -- --noudevsync --noudevrules "$@"
    fi
    /bin/busybox timeout -s TERM -k 1 5 /lib/ld-musl-aarch64.so.1 \
        --library-path "$tools/lib:/lib:/usr/lib" "$tools/bin/$executable" "$@"
}

release_firmware() {
    [ "$keep_firmware" = 0 ] || return 0
    if [ "$mounted" = 1 ]; then
        umount "$target/partition" || return 0
        mounted=0
    fi
    if [ "$mapped" = 1 ]; then
        firmware_tool dmsetup remove orca-gpu-vendor >/dev/null 2>&1 || return 0
        mapped=0
    fi
    [ ! -f "$target/table" ] || rm "$target/table"
    rmdir "$target/partition" "$target" 2>/dev/null || :
}

shader_available() {
    directory=$1
    for name in a610_zap.mdt a610_zap.b00 a610_zap.b01 a610_zap.b02; do
        file=$directory/$name
        [ -f "$file" ] && [ ! -L "$file" ] || return 1
        size=$(stat -c %s "$file") || return 1
        [ "$size" -gt 0 ] && [ "$size" -le 8388608 ] || return 1
    done
    # The authenticated MDT loader in the kernel still verifies the shader.
    ln -s "$directory" "$target/image"
}

try_vendor() {
    super=$(find_ufs_partition /sys super) || {
        echo "ORCA firmware super partition unavailable"
        return 1
    }
    sectors=$(cat "/sys/class/block/$super/size") || return 1
    case "$sectors" in ''|*[!0-9]*) return 1 ;; esac
    [ -b "/dev/$super" ] || return 1
    [ -x "$tools/bin/lpdump" ] && [ -x "$tools/bin/dmsetup" ] || return 1
    # Never take ownership of a mapping created by another process.
    if firmware_tool dmsetup info orca-gpu-vendor >/dev/null 2>&1; then
        echo "ORCA firmware vendor mapping already exists, leaving it unchanged"
        return 1
    fi
    for slot in 0 1; do
        for partition in vendor_a vendor_b; do
            if ! firmware_tool lpdump --slot="$slot" "/dev/$super" 2>/dev/null |
                awk -v want="$partition" -v slot="$slot" -v backing="/dev/$super" -v limit="$sectors" \
                    -f "$tools/vendor-table.awk" >"$target/table"; then
                echo "ORCA firmware $partition metadata slot $slot unavailable"
                continue
            fi
            if ! firmware_tool dmsetup create orca-gpu-vendor --readonly "$target/table" >/dev/null 2>&1; then
                echo "ORCA firmware read-only vendor mapping failed"
                return 1
            fi
            mapped=1
            firmware_tool dmsetup mknodes orca-gpu-vendor >/dev/null 2>&1 || :
            mounted=0
            if mount -t erofs -o ro,nosuid,nodev,noexec /dev/mapper/orca-gpu-vendor "$target/partition" 2>/dev/null ||
                mount -t ext4 -o ro,noload,nosuid,nodev,noexec /dev/mapper/orca-gpu-vendor "$target/partition" 2>/dev/null; then
                mounted=1
                if shader_available "$target/partition/firmware"; then
                    keep_firmware=1
                    rm "$target/table"
                    echo "ORCA device-local ZAP available, vendor mapped and mounted read-only"
                    return 0
                fi
                echo "ORCA firmware $partition has no complete A610 shader"
            else
                echo "ORCA firmware $partition read-only mount failed"
            fi
            if [ "$mounted" = 1 ]; then
                umount "$target/partition" || return 1
                mounted=0
            fi
            firmware_tool dmsetup remove orca-gpu-vendor >/dev/null 2>&1 || return 1
            mapped=0
        done
    done
    return 1
}

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
target=/run/orca/device-firmware
mkdir -m 700 "$target"
mkdir -m 700 "$target/partition"
tools=/opt/orca/firmware-tools
mounted=0
mapped=0
keep_firmware=0
trap release_firmware EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
for suffix in _a _b; do
    partition=$(find_firmware_partition /sys "$suffix") || {
        echo "ORCA firmware modem$suffix partition unavailable"
        continue
    }
    device=/dev/$partition
    [ -b "$device" ] || continue
    if ! mount -t vfat -o ro,nosuid,nodev,noexec,shortname=lower,fmask=077,dmask=077 "$device" "$target/partition"; then
        echo "ORCA firmware modem$suffix read-only mount failed"
        continue
    fi
    mounted=1
    if shader_available "$target/partition/image"; then
        keep_firmware=1
        echo "ORCA device-local ZAP available, modem mounted read-only"
        exit 0
    fi
    echo "ORCA firmware modem$suffix has no complete A610 shader"
    umount "$target/partition" || exit 1
    mounted=0
done
if try_vendor; then exit 0; fi
echo "ORCA device-local ZAP unavailable, GPU firmware remains incomplete" >&2
exit 1
