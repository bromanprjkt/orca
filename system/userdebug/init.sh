#!/bin/sh
# PID 1 starts on the read-only ext4 root selected by the kernel.
set -eu
export PATH=/sbin:/bin:/usr/sbin:/usr/bin
umask 022
stage=identity
halt_boot() {
    printf 'ORCA userdebug stopped at %s\n' "$stage" >&2
    while :; do sleep 60; done
}
[ "$$" = 1 ] && [ "$(id -u)" = 0 ] || exit 1
trap halt_boot EXIT
[ "$(uname -m)" = aarch64 ] && [ "$(uname -r)" = "$(cat /etc/orca-topaz)" ] || exit 1
[ "$(cat /etc/orca-profile)" = topaz-userdebug ] || exit 1
stage='kernel mounts'
mount -t proc -o nosuid,nodev,noexec proc /proc
mount -t sysfs -o nosuid,nodev,noexec sysfs /sys
stage='UFS root'
# Use mountinfo's device number, not an unstable SCSI drive letter.
verify_root() {
    dev=$(awk '$5 == "/" && $4 == "/" && $6 ~ /^ro(,|$)/ && $(NF-2) == "ext4" {print $3}' "$1") || return 1
    case "$dev" in ''|*[!0-9:]*) return 1 ;; esac
    block=$(readlink -f "$2/dev/block/$dev") || return 1
    case "$block" in
        "$2"/devices/*/4804000.*/host*/target*/*/block/sd*/sd*) ;;
        *) return 1 ;;
    esac
    [ -f "$block/partition" ] && grep -qx 'PARTNAME=userdata' "$block/uevent" &&
        grep -qx 'DEVTYPE=partition' "$block/uevent"
}
verify_root /proc/self/mountinfo /sys || exit 1
stage='remount ext4'
mount -t ext4 -o remount,rw,nosuid,nodev /dev/root /
grep -Eq '^[^ ]+ / ext4 rw(,| )' /proc/mounts || exit 1
# OpenRC manages /run, proc and sysfs after this point.
printf 'ORCA userdebug | root=PARTLABEL=userdata | ext4 rw\n'
stage='BusyBox init'
exec /sbin/init
