#!/bin/sh
# Expose only this device's existing ZAP shader through read-only mounts.
set -eu

gpu_find_partition() {
    gpu_sysfs=$1
    gpu_label=$2
    case "$gpu_label" in modem_a|modem_b|super) ;; *) return 1 ;; esac
    gpu_found=
    gpu_scanned=0
    for gpu_node in "$gpu_sysfs"/class/block/sd*; do
        gpu_scanned=$((gpu_scanned + 1))
        [ "$gpu_scanned" -le 256 ] || return 1
        [ -f "$gpu_node/partition" ] && [ -f "$gpu_node/uevent" ] || continue
        grep -qx "PARTNAME=$gpu_label" "$gpu_node/uevent" || continue
        grep -qx 'DEVTYPE=partition' "$gpu_node/uevent" || return 1
        case $(readlink -f "$gpu_node") in
            "$gpu_sysfs"/devices/*/4804000.*/host*/target*/*/block/sd*/sd*) ;;
            *) return 1 ;;
        esac
        [ -z "$gpu_found" ] || return 1
        gpu_found=$(basename "$gpu_node")
    done
    [ -n "$gpu_found" ] && printf '%s\n' "$gpu_found"
}

gpu_block_device() { [ -b "$1" ]; }
gpu_tool() { /bin/busybox timeout -s TERM -k 1 5 "$@"; }
gpu_dm() { gpu_tool dmsetup --noudevsync --noudevrules "$@"; }
gpu_mount_modem() {
    gpu_tool mount -t vfat -o ro,nosuid,nodev,noexec,shortname=lower,fmask=077,dmask=077 "$1" "$2"
}
gpu_mount_vendor() {
    gpu_tool mount -t erofs -o ro,nosuid,nodev,noexec "$1" "$2" 2>/dev/null ||
        gpu_tool mount -t ext4 -o ro,noload,nosuid,nodev,noexec "$1" "$2"
}
gpu_unmount() { gpu_tool umount "$1"; }
gpu_make_table() { gpu_tool "$1" "--slot=$2" "--partition=$3" "--device=$4"; }

gpu_mount_matches() {
    awk -v source="$1" -v target="$2" -v kind="$3" '
        $4 == "/" && $5 == target && $6 ~ /^ro(,|$)/ &&
        $6 ~ /(^|,)nosuid(,|$)/ && $6 ~ /(^|,)nodev(,|$)/ && $6 ~ /(^|,)noexec(,|$)/ {
            for (i = 7; i <= NF - 3; i++)
                if ($i == "-" && $(i+2) == source && $(i+3) ~ /^ro(,|$)/ &&
                    ((kind == "modem" && $(i+1) == "vfat") ||
                     (kind == "vendor" && ($(i+1) == "ext4" || $(i+1) == "erofs")))) count++
        }
        END { exit count != 1 }
    ' "$4"
}

gpu_bounded_file() {
    [ -f "$1" ] && [ ! -L "$1" ] || return 1
    gpu_size=$(stat -c %s "$1") || return 1
    case "$gpu_size" in ''|*[!0-9]*) return 1 ;; esac
    [ "$gpu_size" -gt 0 ] && [ "$gpu_size" -le 8388608 ]
}

gpu_shader_available() {
    gpu_directory=$1
    [ -d "$gpu_directory" ] && [ ! -L "$gpu_directory" ] || return 1
    for gpu_name in a610_zap.mdt a610_zap.b00 a610_zap.b01 a610_zap.b02; do
        gpu_bounded_file "$gpu_directory/$gpu_name" || return 1
    done
    gpu_index=0
    while [ "$gpu_index" -lt 32 ]; do
        gpu_name=$(printf 'a610_zap.b%02d' "$gpu_index")
        if [ -e "$gpu_directory/$gpu_name" ] || [ -L "$gpu_directory/$gpu_name" ]; then
            gpu_bounded_file "$gpu_directory/$gpu_name" || return 1
        fi
        gpu_index=$((gpu_index + 1))
    done
}

gpu_discover() (
    gpu_sysfs=$1
    gpu_devices=$2
    gpu_mountinfo=$3
    gpu_target=$4
    gpu_helper=$5
    gpu_mounted=0
    gpu_mapped=0
    gpu_keep=0
    # An existing directory or mapping belongs to another invocation.
    mkdir -m 0700 "$gpu_target" || return 1
    gpu_cleanup() {
        [ "$gpu_keep" = 0 ] || return 0
        [ ! -L "$gpu_target/image" ] || rm "$gpu_target/image"
        if [ "$gpu_mounted" = 1 ]; then
            gpu_unmount "$gpu_target/partition" || return 0
        fi
        if [ "$gpu_mapped" = 1 ]; then
            gpu_dm remove orca-gpu-vendor >/dev/null 2>&1 || return 0
        fi
        [ ! -f "$gpu_target/table" ] || rm "$gpu_target/table"
        rmdir "$gpu_target/partition" "$gpu_target" 2>/dev/null || :
    }
    trap gpu_cleanup EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    mkdir -m 0700 "$gpu_target/partition" || return 1
    for gpu_label in modem_a modem_b; do
        gpu_partition=$(gpu_find_partition "$gpu_sysfs" "$gpu_label") || continue
        gpu_device=$gpu_devices/$gpu_partition
        gpu_block_device "$gpu_device" || continue
        if gpu_mount_modem "$gpu_device" "$gpu_target/partition"; then
            gpu_mounted=1
            if gpu_mount_matches "$gpu_device" "$gpu_target/partition" modem "$gpu_mountinfo" &&
                gpu_shader_available "$gpu_target/partition/image"; then
                ln -s "$gpu_target/partition/image" "$gpu_target/image" || return 1
                gpu_keep=1
                printf 'ORCA native GPU ZAP ready source=device-modem mode=read-only authentication=kernel-PAS\n'
                return 0
            fi
            gpu_unmount "$gpu_target/partition" || return 1
            gpu_mounted=0
        fi
    done
    [ -x "$gpu_helper" ] && [ ! -L "$gpu_helper" ] || return 1
    gpu_partition=$(gpu_find_partition "$gpu_sysfs" super) || return 1
    gpu_device=$gpu_devices/$gpu_partition
    gpu_block_device "$gpu_device" || return 1
    if gpu_dm info orca-gpu-vendor >/dev/null 2>&1; then
        printf 'ORCA native GPU firmware unavailable reason=existing-vendor-mapping\n' >&2
        return 1
    fi
    for gpu_slot in 0 1; do
        for gpu_label in vendor_a vendor_b; do
            if ! gpu_make_table "$gpu_helper" "$gpu_slot" "$gpu_label" "$gpu_device" >"$gpu_target/table"; then
                continue
            fi
            if ! gpu_dm create orca-gpu-vendor --readonly "$gpu_target/table" >/dev/null 2>&1; then
                return 1
            fi
            gpu_mapped=1
            gpu_dm mknodes orca-gpu-vendor >/dev/null 2>&1 || :
            if gpu_mount_vendor "$gpu_devices/mapper/orca-gpu-vendor" "$gpu_target/partition"; then
                gpu_mounted=1
                if gpu_mount_matches "$gpu_devices/mapper/orca-gpu-vendor" "$gpu_target/partition" vendor "$gpu_mountinfo" &&
                    gpu_shader_available "$gpu_target/partition/firmware"; then
                    ln -s "$gpu_target/partition/firmware" "$gpu_target/image" || return 1
                    rm "$gpu_target/table"
                    gpu_keep=1
                    printf 'ORCA native GPU ZAP ready source=device-vendor mode=read-only authentication=kernel-PAS\n'
                    return 0
                fi
                gpu_unmount "$gpu_target/partition" || return 1
                gpu_mounted=0
            fi
            gpu_dm remove orca-gpu-vendor >/dev/null 2>&1 || return 1
            gpu_mapped=0
        done
    done
    printf 'ORCA native GPU firmware unavailable reason=no-complete-device-shader\n' >&2
    return 1
)

gpu_main() {
    [ "$#" = 0 ] && [ "$(id -u)" = 0 ] && [ "$(uname -m)" = aarch64 ] || return 1
    [ "$(cat /etc/orca-profile)" = topaz-native ] || return 1
    /usr/libexec/orca/topaz-session --requested || return 1
    [ -d /run/orca ] && [ ! -L /run/orca ] && [ "$(stat -c %u /run/orca)" = 0 ] || return 1
    case $(stat -c %a /run/orca) in 700|711|755) ;; *) return 1 ;; esac
    umask 077
    gpu_discover /sys /dev /proc/self/mountinfo /run/orca/device-firmware /usr/libexec/orca/gpu-vendor-table
}

if [ "$#" -gt 0 ] && [ "$1" = --library ]; then return 0; fi
gpu_main "$@"
