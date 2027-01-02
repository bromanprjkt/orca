#!/bin/sh
# Keep device-local modem firmware on its existing read-only VFAT partition.
set -eu

radio_find_modem_partition() {
    radio_sysfs=$1
    radio_label=$2
    case "$radio_label" in modem_a|modem_b) ;; *) return 1 ;; esac
    radio_found=''
    radio_scanned=0
    for radio_node in "$radio_sysfs"/class/block/sd*; do
        radio_scanned=$((radio_scanned + 1))
        [ "$radio_scanned" -le 256 ] || return 1
        [ -f "$radio_node/partition" ] && [ -f "$radio_node/uevent" ] || continue
        grep -qx "PARTNAME=$radio_label" "$radio_node/uevent" || continue
        grep -qx 'DEVTYPE=partition' "$radio_node/uevent" || return 1
        radio_path=$(readlink -f "$radio_node") || return 1
        case "$radio_path" in
            "$radio_sysfs"/devices/*/4804000.*/host*/target*/*/block/sd*/sd*) ;;
            *) return 1 ;;
        esac
        [ -z "$radio_found" ] || return 1
        radio_found=$(basename "$radio_node")
    done
    [ -n "$radio_found" ] && printf '%s\n' "$radio_found"
}

radio_block_device() {
    [ -b "$1" ]
}

radio_mount_partition() {
    /bin/busybox timeout -s TERM -k 1 5 mount -t vfat \
        -o ro,nosuid,nodev,noexec,shortname=lower,fmask=077,dmask=077 "$1" "$2"
}

radio_unmount_partition() {
    /bin/busybox timeout -s TERM -k 1 5 umount "$1"
}

radio_validate_metadata() {
    /bin/busybox timeout -s TERM -k 1 10 "$1" "$2" "$3"
}

radio_request_modem_start() {
    printf 'start\n' >"$1/state"
}

radio_bounded_file() {
    [ -f "$1" ] && [ ! -L "$1" ] || return 1
    radio_size=$(stat -c %s "$1") || return 1
    case "$radio_size" in ''|*[!0-9]*) return 1 ;; esac
    [ "$radio_size" -gt 0 ] && [ "$radio_size" -le 110100480 ]
}

radio_check_image() {
    radio_source=$1
    [ -d "$radio_source" ] && [ ! -L "$radio_source" ] || return 1
    radio_bounded_file "$radio_source/modem.mdt" || return 1
    radio_index=0
    while [ "$radio_index" -lt 100 ]; do
        radio_name=$(printf 'modem.b%02d' "$radio_index")
        if [ -e "$radio_source/$radio_name" ] || [ -L "$radio_source/$radio_name" ]; then
            radio_bounded_file "$radio_source/$radio_name" || return 1
        fi
        radio_index=$((radio_index + 1))
    done
}

radio_mount_matches() {
    # The runtime directory has no spaces or mountinfo escapes.
    awk -v source="$1" -v target="$2" '
        $4 == "/" && $5 == target && $6 ~ /^ro(,|$)/ &&
        $6 ~ /(^|,)nosuid(,|$)/ && $6 ~ /(^|,)nodev(,|$)/ && $6 ~ /(^|,)noexec(,|$)/ {
            for (i = 7; i <= NF - 3; i++) {
                if ($i == "-" && $(i+1) == "vfat" && $(i+2) == source &&
                    $(i+3) ~ /^ro(,|$)/) count++
            }
        }
        END { exit count != 1 }
    ' "$3"
}

radio_publish_image() {
    radio_source=$1
    radio_output=$2
    mkdir -m 700 "$radio_output" || return 1
    ln -s "$radio_source/modem.mdt" "$radio_output/modem.mdt" || return 1
    radio_index=0
    while [ "$radio_index" -lt 100 ]; do
        radio_name=$(printf 'modem.b%02d' "$radio_index")
        if [ -f "$radio_source/$radio_name" ]; then
            ln -s "$radio_source/$radio_name" "$radio_output/$radio_name" || return 1
        fi
        radio_index=$((radio_index + 1))
    done
}

radio_release_image() {
    radio_index=0
    rm -f "$1/image/modem.mdt"
    while [ "$radio_index" -lt 100 ]; do
        radio_name=$(printf 'modem.b%02d' "$radio_index")
        rm -f "$1/image/$radio_name"
        radio_index=$((radio_index + 1))
    done
    rmdir "$1/image" 2>/dev/null || :
}

radio_discover_modem() (
    # A subshell keeps cleanup ownership separate from the caller.
    radio_sysfs=$1
    radio_devices=$2
    radio_mountinfo=$3
    radio_target=$4
    radio_mounted=0
    radio_keep=0
    mkdir -m 700 "$radio_target" || return 1
    radio_cleanup() {
        [ "$radio_keep" = 0 ] || return 0
        radio_release_image "$radio_target"
        if [ "$radio_mounted" = 1 ]; then
            radio_unmount_partition "$radio_target/partition" || return 0
        fi
        rmdir "$radio_target/partition" "$radio_target" 2>/dev/null || :
    }
    trap radio_cleanup EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    mkdir -m 700 "$radio_target/partition" || return 1
    for radio_label in modem_a modem_b; do
        radio_partition=$(radio_find_modem_partition "$radio_sysfs" "$radio_label") || continue
        radio_device=$radio_devices/$radio_partition
        radio_block_device "$radio_device" || continue
        if ! radio_mount_partition "$radio_device" "$radio_target/partition"; then
            continue
        fi
        radio_mounted=1
        if radio_mount_matches "$radio_device" "$radio_target/partition" "$radio_mountinfo" &&
            radio_check_image "$radio_target/partition/image" &&
            radio_publish_image "$radio_target/partition/image" "$radio_target/image"; then
            radio_keep=1
            printf 'ORCA device-local modem files exposed from a read-only mount\n'
            return 0
        fi
        radio_release_image "$radio_target"
        radio_unmount_partition "$radio_target/partition" || return 1
        radio_mounted=0
    done
    printf 'ORCA device-local modem firmware unavailable\n' >&2
    return 1
)

radio_start_rejected() {
    printf 'ORCA modem start rejected (%s)\n' "$1" >&2
}

radio_find_modem_remoteproc() {
    radio_sysfs=$1
    radio_found=''
    radio_scanned=0
    for radio_proc in "$radio_sysfs"/class/remoteproc/remoteproc*; do
        radio_scanned=$((radio_scanned + 1))
        [ "$radio_scanned" -le 16 ] || return 1
        [ -d "$radio_proc" ] || continue
        [ "$(readlink -f "$radio_proc/device/of_node")" = \
            "$radio_sysfs/firmware/devicetree/base/soc/remoteproc-mss@6080000" ] || continue
        [ "$(readlink -f "$radio_proc/device/driver")" = \
            "$radio_sysfs/bus/platform/drivers/qcom_q6v5_pas" ] || {
            radio_start_rejected 'remoteproc driver'; return 1;
        }
        radio_compatible=$(tr '\000' '\n' <"$radio_proc/device/of_node/compatible") || {
            radio_start_rejected 'remoteproc compatible unreadable'; return 1;
        }
        [ "$radio_compatible" = qcom,sm6225-mpss-pas ] || {
            radio_start_rejected 'remoteproc compatible'; return 1;
        }
        [ -z "$radio_found" ] || {
            radio_start_rejected 'remoteproc ambiguous'; return 1;
        }
        radio_found=$radio_proc
    done
    [ -n "$radio_found" ] || { radio_start_rejected 'remoteproc absent'; return 1; }
    printf '%s\n' "$radio_found"
}

radio_start_modem() {
    radio_sysfs=$1
    radio_target=$2
    radio_validator=$3
    radio_mountinfo=$4
    [ -x "$radio_validator" ] && [ ! -L "$radio_validator" ] || {
        radio_start_rejected 'validator unavailable'; return 1;
    }
    radio_proc=$(radio_find_modem_remoteproc "$radio_sysfs") || return 1
    [ "$(cat "$radio_proc/firmware")" = qcom/xiaomi/topaz/modem.mdt ] || {
        radio_start_rejected 'firmware property'; return 1;
    }
    [ "$(cat "$radio_proc/state")" = offline ] || {
        radio_start_rejected 'remoteproc not offline'; return 1;
    }
    [ -d "$radio_target" ] && [ ! -L "$radio_target" ] || {
        radio_start_rejected 'firmware runtime directory'; return 1;
    }
    radio_source=$(readlink "$radio_target/image/modem.mdt") || {
        radio_start_rejected 'firmware link missing'; return 1;
    }
    [ "$radio_source" = "$radio_target/partition/image/modem.mdt" ] || {
        radio_start_rejected 'firmware link target'; return 1;
    }
    radio_device=$(awk -v target="$radio_target/partition" '$5 == target {
        for (i = 7; i <= NF - 3; i++) if ($i == "-" && $(i+1) == "vfat") print $(i+2)
    }' "$radio_mountinfo") || { radio_start_rejected 'mount table unreadable'; return 1; }
    case "$radio_device" in
        /dev/sd[a-z][0-9]|/dev/sd[a-z][0-9][0-9]) ;;
        *) radio_start_rejected 'firmware source device'; return 1 ;;
    esac
    radio_verified=0
    for radio_label in modem_a modem_b; do
        radio_partition=$(radio_find_modem_partition "$radio_sysfs" "$radio_label") || continue
        if [ "$radio_device" = "/dev/$radio_partition" ]; then radio_verified=1; fi
    done
    [ "$radio_verified" = 1 ] || { radio_start_rejected 'firmware partition label'; return 1; }
    radio_mount_matches "$radio_device" "$radio_target/partition" "$radio_mountinfo" || {
        radio_start_rejected 'firmware mount options'; return 1;
    }
    radio_check_image "$radio_target/partition/image" || {
        radio_start_rejected 'firmware files'; return 1;
    }
    radio_validate_metadata "$radio_validator" "$radio_target/partition/image" \
        "$radio_sysfs/firmware/devicetree/base" || {
        radio_start_rejected 'firmware metadata validation'; return 1;
    }
    # PAS authentication and reset remain in the kernel after this explicit request.
    [ "$(cat "$radio_proc/state")" = offline ] || {
        radio_start_rejected 'remoteproc state changed'; return 1;
    }
    radio_request_modem_start "$radio_proc" || {
        radio_start_rejected 'kernel start request'; return 1;
    }
    [ "$(cat "$radio_proc/state")" = running ] || {
        radio_start_rejected 'remoteproc not running'; return 1;
    }
    printf 'ORCA authenticated modem remoteproc reached running state\n'
}

radio_main() {
    [ "$(id -u)" = 0 ] && [ "$(uname -m)" = aarch64 ] || return 1
    [ -d /run/orca ] && [ ! -L /run/orca ] || return 1
    radio_validator=/usr/libexec/orca/radio-mdt-validate
    case $(cat /etc/orca-profile) in
        topaz-native) /usr/libexec/orca/topaz-session --requested || return 1 ;;
        topaz-userdebug)
            [ -f /etc/orca-topaz ] || return 1
            radio_validator=/sbin/orca-radio-mdt-validate
            ;;
        *) return 1 ;;
    esac
    umask 077
    [ "$#" -le 1 ] || return 1
    radio_action=discover
    if [ "$#" -gt 0 ]; then radio_action=$1; fi
    case "$radio_action" in
        discover) radio_discover_modem /sys /dev /proc/self/mountinfo /run/orca/radio-firmware ;;
        start-modem) radio_start_modem /sys /run/orca/radio-firmware \
            "$radio_validator" /proc/self/mountinfo ;;
        bring-up)
            printf 'ORCA_NATIVE_RADIO_START stage=firmware\n'
            radio_discover_modem /sys /dev /proc/self/mountinfo /run/orca/radio-firmware || return 1
            printf 'ORCA_NATIVE_RADIO_START stage=modem\n'
            radio_start_modem /sys /run/orca/radio-firmware "$radio_validator" /proc/self/mountinfo
            ;;
        *) return 1 ;;
    esac
}

radio_main "$@"
