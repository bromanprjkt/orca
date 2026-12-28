#!/bin/ash
# shellcheck shell=dash
# Privileged helper for the isolated QEMU virtio Ethernet preview.
set -eu
grep -qw orca_preview=virt /proc/cmdline
grep -qw orca_preview_net=1 /proc/cmdline
grep -aq linux,dummy-virt /sys/firmware/devicetree/base/compatible
[ "$(basename "$(readlink /sys/class/net/eth0/device/driver)")" = virtio_net ]

dir=/run/orca-network
umask 022
mkdir -m 755 "$dir"
mkfifo -m 620 "$dir/request"
chown root:nobody "$dir/request"
exec 3<>"$dir/request"

publish() {
    printf '%s\n' "$*" >"$dir/next"
    mv -f "$dir/next" "$dir/state"
    echo "ORCA network: $*"
}

disconnect() {
    /sbin/ip link set dev eth0 down && /sbin/ip -4 address flush dev eth0
}

connect() {
    /sbin/ip link set dev eth0 up &&
        /sbin/udhcpc -i eth0 -q -n -t 3 -T 2 -s /preview/lease 3>&- &&
        /sbin/ip -4 address show dev eth0 | grep -Fq 'inet 10.0.2.15/24 '
}

if disconnect; then publish off; else publish error; fi
# Read one byte at a time. The UI cannot supply commands, addresses or interface names.
# BusyBox ash supports single-byte reads.
# shellcheck disable=SC3045
while IFS= read -r -n 1 request <&3; do
    case "$request" in
        0)
            if disconnect; then publish off; else publish error; fi
            ;;
        1)
            publish connecting
            if connect; then
                publish 'connected 10.0.2.15'
            else
                disconnect || true
                publish error
            fi
            ;;
    esac
done
