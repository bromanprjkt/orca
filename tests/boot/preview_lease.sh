#!/bin/sh
# Apply only the lease issued on the isolated QEMU subnet. Leave DNS and routing alone.
case "$1" in
    bound|renew)
        test "${interface:-}" = eth0 || exit 1
        test "${ip:-}" = 10.0.2.15 || exit 1
        exec /sbin/ip address replace 10.0.2.15/24 dev eth0
        ;;
esac
