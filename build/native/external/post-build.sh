#!/bin/sh
set -eu
root=$1
case "$ORCA_NATIVE_BUILD_ID" in *[!a-z0-9-]*|'') exit 1 ;; esac
install -d "$root/etc" "$root/usr/lib" "$root/usr/share/orca"
printf '%s\n' 'NAME="ORCA"' 'ID=orca' 'PRETTY_NAME="ORCA native development"' \
    'VERSION_ID=0' "BUILD_ID=$ORCA_NATIVE_BUILD_ID" 'VARIANT="Source-built console"' \
    'VARIANT_ID=native-console' > "$root/usr/lib/os-release"
if [ -L "$root/etc/os-release" ]; then
    rm "$root/etc/os-release"
fi
cp "$root/usr/lib/os-release" "$root/etc/os-release"
install -m 0644 "$BR2_EXTERNAL_ORCA_PATH/inittab" "$root/etc/inittab"
install -d "$root/etc/init.d" "$root/etc/runlevels/default"
install -m 0755 "$BR2_EXTERNAL_ORCA_PATH/orca-native-check" "$root/etc/init.d/orca-native-check"
ln -snf ../../init.d/orca-native-check "$root/etc/runlevels/default/orca-native-check"
install -d "$root/usr/libexec/orca"
install -m 0755 "$BR2_EXTERNAL_ORCA_PATH/native-ready" "$root/usr/libexec/orca/native-ready"
install -m 0755 "$BR2_EXTERNAL_ORCA_PATH/native-ui-check" "$root/usr/libexec/orca/native-ui-check"
printf '%s\n' 'architecture_status=MIGRATING' 'native_toolkit=experimental' \
    'native_runtime=experimental' 'native_compositor=experimental' 'native_ui_autostart=disabled' \
    'android_environment=not-implemented' \
    > "$root/usr/share/orca/platform-status"
# Retain BusyBox PID 1 and ORCA's existing init -> OpenRC contract.
ln -snf ../bin/busybox "$root/sbin/init"
# This skeleton entry belongs to Buildroot's SysV compatibility service.
# ORCA invokes OpenRC directly and intentionally does not install that service.
rm -f "$root/etc/runlevels/default/sysv-rcs"
