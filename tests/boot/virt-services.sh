#!/bin/sh
# This entry point is present only in the diskless service test.
set -eu
trap 'echo "ORCA guest check failed"' EXIT
grep -qw orca_test=virt /proc/cmdline
grep -aq linux,dummy-virt /sys/firmware/devicetree/base/compatible
[ "$(uname -m)" = aarch64 ]
[ "$(uname -r)" = "$(cat /expected-release)" ]
[ "$(rc-status --runlevel)" = default ]
[ ! -d /sys/block/vda ]
if [ -d /preview/modules ]; then
    for module in /preview/modules/*.ko; do insmod "$module"; done
fi
for _ in $(seq 1 30); do
    [ -b /dev/zram0 ] && [ -c /dev/input/event0 ] && [ -c /dev/fb0 ] && [ -d /sys/class/net/eth1 ] && break
    sleep 1
done
[ "$(cat /sys/class/graphics/fb0/virtual_size)" = 360,640 ]
[ "$(cat /sys/class/input/event0/device/name)" = 'QEMU Virtio Tablet' ]
[ -c /dev/tty1 ]
echo 'virt: framebuffer and tablet OK'
ip link set eth0 up
ip link set eth1 up
[ "$(cat /sys/class/net/eth0/carrier)" = 1 ]
[ "$(cat /sys/class/net/eth1/carrier)" = 1 ]
# Wait for IPv6 address configuration on both ports of the private QEMU hub.
for _ in $(seq 1 15); do
    if [ "$(grep -Ec '^fe80.* [08]0 +eth[01]$' /proc/net/if_inet6)" -eq 2 ]; then break; fi
    sleep 1
done
/network-check
echo 'virt: bidirectional virtio UDP OK'
mkdir /run/binder
/binder-check
[ ! -e /run/binder/binder-control ]
echo 'virt: private binderfs request and reply OK'
grep -q '^some ' /proc/pressure/memory
mkdir /run/cgroup
mount -t cgroup2 none /run/cgroup
grep -qw memory /run/cgroup/cgroup.controllers
echo +memory > /run/cgroup/cgroup.subtree_control
mkdir /run/cgroup/load
echo 8388608 > /run/cgroup/load/memory.max
echo 16777216 > /run/cgroup/load/memory.swap.max
# Only an unused, virtual RAM block device inside this QEMU guest can be used.
[ "$(readlink -f /sys/block/zram0)" = /sys/devices/virtual/block/zram0 ]
[ "$(cat /sys/block/zram0/disksize)" = 0 ]
[ "$(wc -l < /proc/swaps)" -eq 1 ]
echo 16777216 > /sys/block/zram0/disksize
mkswap /dev/zram0
swapon /dev/zram0
grep -q '^/dev/zram0' /proc/swaps
/bin/sh -ec 'echo $$ > /run/cgroup/load/cgroup.procs; exec /memory-check'
grep -qx 'oom_kill 0' /run/cgroup/load/memory.events
swapoff /dev/zram0
rmdir /run/cgroup/load
umount /run/cgroup
echo 'virt: cgroup and zram OK'
exec /bin/sh /guest-check
