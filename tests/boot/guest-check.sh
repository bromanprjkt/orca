#!/bin/sh
# Only the ephemeral QEMU initramfs includes this test.
set -eu
trap 'echo "ORCA guest check failed"' EXIT
[ "$(uname -m)" = aarch64 ]
grep -qw orca_test=virt /proc/cmdline
grep -aq 'linux,dummy-virt' /sys/firmware/devicetree/base/compatible
[ "$(readlink /proc/1/exe)" = /bin/busybox ]
[ -c /dev/ttyAMA0 ]
[ -f /expected-packages ]
[ ! -e /run/orca-test-started ]
touch /run/orca-test-started
[ "$(hostname)" = orca ]
[ "$(rc-status --runlevel)" = default ]
echo 'ORCA runlevel default'
for service in devfs sysfs hostname; do
    rc-service "$service" status
    echo "ORCA started $service"
done
apk --no-network --no-cache info --exists busybox openrc musl apk-tools
apk --no-network --no-cache info | sort | cmp - /expected-packages
/bin/sh /inventory > /run/inventory
cat /run/inventory
grep -q '^cpu[[:space:]]1$' /run/inventory
echo 'ORCA inventory OK'
rc-service loopback start
rc-service loopback status
ping -n -c 1 -W 5 127.0.0.1
echo 'ORCA loopback OK'
rc-service hostname stop
if rc-service hostname status; then exit 1; fi
# Exceed Linux's hostname limit only in the disposable RAM filesystem.
printf '%065d\n' 0 > /etc/hostname
if rc-service hostname start > /run/hostname-failure 2>&1; then exit 1; fi
grep -q 'Failed to set the hostname' /run/hostname-failure || { cat /run/hostname-failure; exit 1; }
if rc-service hostname status; then exit 1; fi
[ "$(rc-status --runlevel)" = default ]
rc-service loopback status
echo 'ORCA invalid hostname rejected'
printf 'orca\n' > /etc/hostname
rc-service hostname start
rc-service hostname status
[ "$(hostname)" = orca ]
echo 'ORCA service restart OK'
echo 'ORCA userspace OK'
# The host sends a single fixed choice per boot. Never execute serial input.
exec 3</dev/ttyAMA0
echo 'ORCA awaiting action'
IFS= read -r action <&3
case "$action" in
    reboot) echo 'ORCA reboot'; /sbin/reboot ;;
    poweroff) echo 'ORCA poweroff'; /sbin/poweroff ;;
    *) exit 1 ;;
esac
trap - EXIT
