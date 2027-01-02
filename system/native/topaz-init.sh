#!/bin/sh
set -eu
PATH=/usr/sbin:/usr/bin:/sbin:/bin
export PATH
umask 077

topaz_pid_one() { [ "$$" = 1 ]; }
topaz_mountpoint() { /bin/busybox mountpoint -q "$1"; }
topaz_mount() { /bin/busybox mount "$@"; }
topaz_root_check_command() { /usr/libexec/orca/topaz-session --check-root; }
topaz_check_root() {
    if topaz_root_report=$(topaz_root_check_command 2>&1); then
        if [ "$topaz_root_report" = ORCA_NATIVE_TOPAZ_ROOT_CHECKED ]; then
            topaz_log "$topaz_root_report"
            return 0
        fi
    fi
    case "$topaz_root_report" in
        'ORCA_NATIVE_TOPAZ_REJECT reason='*)
            case "${topaz_root_report#ORCA_NATIVE_TOPAZ_REJECT reason=}" in
                execution-context|profile|board|root-mountinfo|root-filesystem|root-device|root-ufs-path|root-ufs-driver|root-partition|root-stat)
                    topaz_init_reason=${topaz_root_report#ORCA_NATIVE_TOPAZ_REJECT reason=}
                    ;;
                *) topaz_init_reason=root-helper ;;
            esac
            ;;
        *) topaz_init_reason=root-helper ;;
    esac
    topaz_log "ORCA_NATIVE_TOPAZ_REJECT reason=$topaz_init_reason"
    return 1
}
topaz_log() {
    printf '%s\n' "$1" >/dev/console || :
    printf '<6>%s\n' "$1" >/dev/kmsg || :
}
topaz_exec_init() { exec /bin/busybox init; }
topaz_failure_pause() { /bin/busybox sleep 10; }
topaz_launch_failure_debug() {
    /usr/libexec/orca/topaz-debug --boot-failed "$topaz_init_stage" >/dev/null 2>&1 &
}

topaz_start_failure_debug() {
    # Diagnostics use RAM only. A rejected root stays read-only.
    topaz_pid_one || return 1
    [ -d /run ] && [ ! -L /run ] || return 1
    topaz_mountpoint /run ||
        topaz_mount -t tmpfs -o mode=0755,nosuid,nodev,noexec,size=16m tmpfs /run || return 1
    topaz_launch_failure_debug
}

topaz_init_failed() {
    trap - EXIT
    topaz_log "ORCA_NATIVE_TOPAZ_INIT_FAILED stage=$topaz_init_stage reason=$topaz_init_reason"
    topaz_start_failure_debug || :
    while :; do
        topaz_failure_pause
        topaz_log "ORCA_NATIVE_TOPAZ_INIT_FAILED stage=$topaz_init_stage reason=$topaz_init_reason"
    done
}

topaz_boot() {
    topaz_init_stage=context
    topaz_pid_one && [ "$#" = 0 ] || return 1
    topaz_init_stage=proc
    topaz_mountpoint /proc || topaz_mount -t proc -o nosuid,nodev,noexec proc /proc || return 1
    topaz_init_stage=sysfs
    topaz_mountpoint /sys || topaz_mount -t sysfs -o nosuid,nodev,noexec sysfs /sys || return 1
    topaz_init_stage=identity
    topaz_log 'ORCA_NATIVE_TOPAZ_INIT stage=identity'
    topaz_check_root || return 1
    topaz_init_stage=root
    topaz_mount -o remount,rw,nosuid,nodev / || return 1
    topaz_init_stage=init
    topaz_log 'ORCA_NATIVE_TOPAZ_INIT root=userdata filesystem=ext4 mode=rw' || return 1
    topaz_exec_init
}

topaz_init_stage=context
topaz_init_reason=unknown
trap topaz_init_failed EXIT
topaz_boot "$@"
