#!/bin/sh
# Count Linux interfaces only. Do not read identifiers, events, block data or radio state.
set -eu
base=${1:-/sys}
case "$base" in
    /*) ;;
    *) echo 'Expected an absolute sysfs directory' >&2; exit 1 ;;
esac
[ -d "$base/class" ] || { echo 'sysfs class directory unavailable' >&2; exit 1; }

count_nodes() {
    label=$1
    parent=$2
    shift 2
    if [ ! -r "$parent" ] || [ ! -x "$parent" ]; then
        printf '%s\tUNKNOWN\n' "$label"
        return
    fi
    count=0
    for node do
        if [ -e "$node" ]; then count=$((count + 1)); fi
    done
    printf '%s\t%d\n' "$label" "$count"
}

cd "$base/class"
count_nodes cpu ../devices/system/cpu ../devices/system/cpu/cpu[0-9]*
count_nodes block block block/*
count_nodes usb_role usb_role usb_role/*
count_nodes connectors drm drm/card*-*/status
count_nodes backlights backlight backlight/*
count_nodes render_nodes drm drm/renderD*
count_nodes kgsl kgsl kgsl/kgsl-*
count_nodes input_events input input/event*
count_nodes power_supplies power_supply power_supply/*
count_nodes thermal_zones thermal thermal/thermal_zone*
count_nodes wakeup_sources wakeup wakeup/*
count_nodes wireless_phys ieee80211 ieee80211/phy*
count_nodes bluetooth bluetooth bluetooth/hci*
count_nodes audio_cards sound sound/card*
count_nodes wwan wwan wwan/*
count_nodes video_nodes video4linux video4linux/video*
count_nodes leds leds leds/*
count_nodes iio ../bus/iio/devices ../bus/iio/devices/iio:device*
count_nodes nfc nfc nfc/nfc*
