#!/bin/sh
# Collect bounded diagnostics for ORCA's own CDC ACM protocol service.
set -eu

usb_hardware_errors() {
    # Count messages retained in the kernel ring. Never forward firmware paths.
    awk '
        function add(name) { if (count[name] < 16) count[name]++ }
        {
            line = tolower($0)
            if (line !~ /fail|error|reject|timed out|timeout|deferred probe pending|supplier.*unavailable/) next
            if (line ~ /qcom.spmi.adc|spmi.temp.alarm|tsens|thermal_zone[0-9]+/) add("thermal")
            if (line ~ /q6core|q6afe|qcom.apr|soundwire|wcd937|asoc|topaz audio/) add("audio")
            if (line ~ /ath10k|wcn3990|cnss/) add("wifi")
            if (line ~ /bluetooth|btqca|bt_qcomsmd|hci[0-9]/) add("bluetooth")
            if (line ~ /remoteproc|q6v5|qcom.pas|topaz modem/) add("remoteproc")
            if (line ~ /firmware/) add("firmware")
        }
        END {
            split("thermal audio wifi bluetooth remoteproc firmware", names, " ")
            for (i = 1; i <= 6; i++)
                printf "hardware_%s_errors=%s\n", names[i], NR ? count[names[i]] + 0 : "unknown"
        }'
}

usb_hardware_failures() {
    # Forward fixed categories and errno only. Firmware paths and unit data
    # must never cross the diagnostic protocol. Deduplicate repeated probes.
    awk '
        {
            line = tolower($0)
            if (line !~ /fail|error|reject|timed out|timeout|deferred probe pending|supplier.*unavailable/) next
            kind = ""
            if (line ~ /remoteproc|q6v5|qcom.pas|topaz modem/) kind = "remoteproc"
            else if (line ~ /ath10k|wcn3990|cnss/) kind = "wifi"
            else if (line ~ /bluetooth|btqca|bt_qcomsmd|hci[0-9]/) kind = "bluetooth"
            else if (line ~ /q6core|q6afe|qcom.apr|soundwire|wcd937|asoc|topaz audio/) kind = "audio"
            else if (line ~ /qcom.spmi.adc|spmi.temp.alarm|tsens|thermal_zone[0-9]+/) kind = "thermal"
            if (!length(kind)) next
            reason = "other"
            if (line ~ /firmware/) reason = "firmware"
            else if (line ~ /clock/) reason = "clock"
            else if (line ~ /regulator|supply/) reason = "regulator"
            else if (line ~ /power.domain|power.sequence|genpd/) reason = "power"
            else if (line ~ /iommu|smmu/) reason = "iommu"
            else if (line ~ /interrupt|irq/) reason = "irq"
            else if (line ~ /memory.region|reserved.memory|carveout/) reason = "memory"
            else if (line ~ /timed out|timeout/) reason = "timeout"
            else if (line ~ /probe/) reason = "probe"
            number = "unknown"
            if (match(line, /(error |failed[: ]+|: )-[0-9]+/)) {
                number = substr(line, RSTART, RLENGTH)
                sub(/^.*-/, "-", number)
                if (length(number) > 5) number = "unknown"
            }
            key = kind SUBSEP reason SUBSEP number
            if (seen[key]++) next
            if (count[kind]++ >= 4) { limited = 1; next }
            printf "hardware_probe=%s reason=%s errno=%s\n", kind, reason, number
        }
        END { if (limited) print "hardware_probe_limited=1" }'
}

usb_radio_events() {
    # Report events retained in the kernel buffer as observations.
    awk '
        /(^|[[:space:]])ath10k_snoc c800000\.[^[:space:]]+: ORCA WLAN probe complete, QMI WLFW lookup active$/ {
            lookup = 1
        }
        /(^|[[:space:]])ath10k_snoc c800000\.[^[:space:]]+: ORCA WLAN firmware ready, core registration queued$/ {
            ready = 1
        }
        END {
            printf "wlan_qmi_lookup=%s\n", lookup ? "observed" : "unknown"
            printf "wlan_fw_ready=%s\n", ready ? "observed" : "unknown"
        }'
}

usb_hardware_count() {
    usb_count_label=$1
    shift
    usb_count_total=0
    usb_count_bound=0
    usb_count_limited=0
    for usb_count_node do
        [ -d "$usb_count_node" ] || continue
        if [ "$usb_count_total" -eq 16 ]; then usb_count_limited=1; break; fi
        usb_count_total=$((usb_count_total + 1))
        if [ -L "$usb_count_node/driver" ] || [ -L "$usb_count_node/device/driver" ]; then
            usb_count_bound=$((usb_count_bound + 1))
        fi
    done
    printf '%s=%d\n%s_driver_bound=%d\n%s_limited=%d\n' \
        "$usb_count_label" "$usb_count_total" "$usb_count_label" "$usb_count_bound" \
        "$usb_count_label" "$usb_count_limited"
}

usb_hardware_number() {
    usb_number_value=$(head -c 24 "$2" 2>/dev/null) || return 0
    usb_number_digits=${usb_number_value#-}
    case "$usb_number_digits" in ''|*[!0-9]*|??????????*) return 0 ;; esac
    printf '%s=%s\n' "$1" "$usb_number_value"
}

usb_hardware_binding() {
    usb_binding_state=absent
    usb_binding_count=0
    for usb_binding_node in "$1"/bus/platform/devices/"$3".*; do
        [ -d "$usb_binding_node" ] || continue
        usb_binding_count=$((usb_binding_count + 1))
        if [ "$usb_binding_count" -gt 16 ]; then usb_binding_state=limited; break; fi
        usb_binding_state=unbound
        if [ -L "$usb_binding_node/driver" ]; then usb_binding_state=bound; break; fi
    done
    # Labels describe fixed board resources. Device and driver names stay local.
    printf 'binding_%s=%s\n' "$2" "$usb_binding_state"
}

usb_thermal_number() {
    [ -f "$2" ] || return 0
    usb_thermal_value=$(head -c 24 "$2" 2>/dev/null) || return 0
    usb_thermal_digits=${usb_thermal_value#-}
    case "$usb_thermal_digits" in ''|*[!0-9]*|??????????*) return 0 ;; esac
    [ "$usb_thermal_value" -ge "$3" ] 2>/dev/null && \
        [ "$usb_thermal_value" -le "$4" ] 2>/dev/null || return 0
    printf '%s=%s\n' "$1" "$usb_thermal_value"
}

usb_thermal_snapshot() {
    printf '\nThermal control\n'
    usb_thermal_trips_seen=0
    usb_thermal_maps_seen=0
    usb_thermal_count=0
    usb_thermal_limited=0
    for usb_thermal_zone in "$1"/class/thermal/thermal_zone[0-9]*; do
        [ -d "$usb_thermal_zone" ] || continue
        if [ "$usb_thermal_count" -ge 16 ]; then usb_thermal_limited=1; break; fi
        usb_thermal_count=$((usb_thermal_count + 1))
        usb_thermal_id=${usb_thermal_zone##*/thermal_zone}
        case "$usb_thermal_id" in ''|*[!0-9]*|????*) continue ;; esac
        [ -f "$usb_thermal_zone/type" ] || continue
        usb_thermal_type=$(head -c 32 "$usb_thermal_zone/type" 2>/dev/null) || continue
        # Names come from locked Khaje, Bengal, PM6125 and Khaje IDP sources.
        case "$usb_thermal_type" in
            mapss|cdsp-hvx|wlan|camera|video|mdm-1|cpu-1-[0-3]|cpuss-[0-2]|mdm-0|display|gpu|\
            xo-therm|pa-therm0|quiet-therm|camera-therm|emmc-ufs-therm|pm6125-tz|rf-pa1-therm-usr) ;;
            *) continue ;;
        esac
        printf 'thermal_zone%s_type=%s\n' "$usb_thermal_id" "$usb_thermal_type"
        usb_thermal_number "thermal_zone${usb_thermal_id}_millidegrees" "$usb_thermal_zone/temp" -273150 250000
        usb_thermal_trip=0
        while [ "$usb_thermal_trip" -lt 16 ] && [ "$usb_thermal_trips_seen" -lt 32 ]; do
            usb_thermal_prefix="thermal_zone${usb_thermal_id}_trip${usb_thermal_trip}"
            usb_thermal_trip_file="$usb_thermal_zone/trip_point_${usb_thermal_trip}"
            if [ -f "${usb_thermal_trip_file}_type" ]; then
                usb_thermal_trip_type=$(head -c 16 "${usb_thermal_trip_file}_type" 2>/dev/null) || usb_thermal_trip_type=unknown
                case "$usb_thermal_trip_type" in active|passive|hot|critical)
                    usb_thermal_trips_seen=$((usb_thermal_trips_seen + 1))
                    printf '%s_type=%s\n' "$usb_thermal_prefix" "$usb_thermal_trip_type"
                    usb_thermal_number "${usb_thermal_prefix}_millidegrees" "${usb_thermal_trip_file}_temp" -273150 250000
                    usb_thermal_number "${usb_thermal_prefix}_hysteresis" "${usb_thermal_trip_file}_hyst" 0 250000 ;;
                esac
            fi
            usb_thermal_trip=$((usb_thermal_trip + 1))
        done
        [ ! -f "$usb_thermal_zone/trip_point_${usb_thermal_trip}_type" ] || printf 'thermal_zone%s_trips_limited=1\n' "$usb_thermal_id"
        usb_thermal_map=0
        while [ "$usb_thermal_map" -lt 16 ] && [ "$usb_thermal_maps_seen" -lt 32 ]; do
            usb_thermal_map_file="$usb_thermal_zone/cdev${usb_thermal_map}"
            if [ -L "$usb_thermal_map_file" ]; then
                usb_thermal_target=$(readlink -f "$usb_thermal_map_file" 2>/dev/null) || usb_thermal_target=
                usb_thermal_target_id=${usb_thermal_target##*/cooling_device}
                case "$usb_thermal_target_id" in ''|*[!0-9]*|????*) ;;
                    *)
                        usb_thermal_maps_seen=$((usb_thermal_maps_seen + 1))
                        usb_thermal_prefix="thermal_zone${usb_thermal_id}_cdev${usb_thermal_map}"
                        printf '%s_cooling_device=%s\n' "$usb_thermal_prefix" "$usb_thermal_target_id"
                        usb_thermal_number "${usb_thermal_prefix}_trip" "${usb_thermal_map_file}_trip_point" -1 15 ;;
                esac
            fi
            usb_thermal_map=$((usb_thermal_map + 1))
        done
        [ ! -L "$usb_thermal_zone/cdev${usb_thermal_map}" ] || printf 'thermal_zone%s_mappings_limited=1\n' "$usb_thermal_id"
    done
    printf 'thermal_zones_examined=%s\nthermal_zones_limited=%s\n' "$usb_thermal_count" "$usb_thermal_limited"
    # Vendor PM6125 trip0 requests CPU0 state 7. Its native max_state is still unknown.
    usb_thermal_count=0
    usb_thermal_limited=0
    for usb_thermal_cdev in "$1"/class/thermal/cooling_device[0-9]*; do
        [ -d "$usb_thermal_cdev" ] || continue
        if [ "$usb_thermal_count" -ge 16 ]; then usb_thermal_limited=1; break; fi
        usb_thermal_count=$((usb_thermal_count + 1))
        usb_thermal_id=${usb_thermal_cdev##*/cooling_device}
        case "$usb_thermal_id" in ''|*[!0-9]*|????*) continue ;; esac
        [ -f "$usb_thermal_cdev/type" ] || continue
        usb_thermal_type=$(head -c 32 "$usb_thermal_cdev/type" 2>/dev/null) || continue
        case "$usb_thermal_type" in cpufreq-cpu0|cpufreq-cpu4) ;; *) continue ;; esac
        printf 'cooling_device%s_type=%s\n' "$usb_thermal_id" "$usb_thermal_type"
        usb_thermal_number "cooling_device${usb_thermal_id}_max_state" "$usb_thermal_cdev/max_state" 0 999999999
        usb_thermal_number "cooling_device${usb_thermal_id}_cur_state" "$usb_thermal_cdev/cur_state" 0 999999999
    done
    printf 'cooling_devices_examined=%s\ncooling_devices_limited=%s\n' "$usb_thermal_count" "$usb_thermal_limited"
}

usb_gpu_snapshot() {
    printf '\nGPU frequency\n'
    usb_gpu_state=absent
    usb_gpu_device=''
    usb_gpu_count=0
    for usb_gpu_node in "$1"/bus/platform/devices/5900000.*; do
        [ -d "$usb_gpu_node" ] || continue
        usb_gpu_count=$((usb_gpu_count + 1))
        if [ "$usb_gpu_count" -gt 1 ]; then usb_gpu_state=ambiguous; break; fi
        usb_gpu_state=unbound
        usb_gpu_driver=$(basename "$(readlink -f "$usb_gpu_node/driver" 2>/dev/null)")
        if [ "$usb_gpu_driver" = adreno ]; then
            usb_gpu_device=$usb_gpu_node
            usb_gpu_state=bound
        fi
    done
    printf 'gpu_binding=%s\n' "$usb_gpu_state"
    [ "$usb_gpu_state" = bound ] || return 0
    usb_gpu_runtime=$(head -c 24 "$usb_gpu_device/power/runtime_status" 2>/dev/null) || usb_gpu_runtime=unknown
    case "$usb_gpu_runtime" in active|suspended|suspending|resuming|unsupported) ;;
        *) usb_gpu_runtime=unknown ;; esac
    printf 'gpu_runtime=%s\n' "$usb_gpu_runtime"
    usb_gpu_freq=''
    usb_gpu_count=0
    for usb_gpu_node in "$usb_gpu_device"/devfreq/*; do
        [ -d "$usb_gpu_node" ] || continue
        usb_gpu_count=$((usb_gpu_count + 1))
        if [ "$usb_gpu_count" -gt 1 ]; then
            printf 'gpu_devfreq=ambiguous\n'
            return 0
        fi
        usb_gpu_freq=$usb_gpu_node
    done
    if [ -z "$usb_gpu_freq" ]; then
        printf 'gpu_devfreq=absent\n'
        return 0
    fi
    printf 'gpu_devfreq=available\n'
    for usb_gpu_field in cur_freq min_freq max_freq; do
        usb_gpu_value=$(head -c 24 "$usb_gpu_freq/$usb_gpu_field" 2>/dev/null) || usb_gpu_value=''
        case "$usb_gpu_value" in ''|*[!0-9]*|???????????*) ;;
            *) printf 'gpu_%s_hz=%s\n' "$usb_gpu_field" "$usb_gpu_value" ;; esac
    done
    usb_gpu_governor=$(head -c 24 "$usb_gpu_freq/governor" 2>/dev/null) || usb_gpu_governor=unknown
    case "$usb_gpu_governor" in simple_ondemand|performance|powersave|userspace|passive) ;;
        *) usb_gpu_governor=unknown ;; esac
    printf 'gpu_governor=%s\n' "$usb_gpu_governor"
}

usb_power_snapshot() {
    printf '\nBattery and charging\n'
    usb_hardware_count power_supplies "$1"/class/power_supply/*
    usb_hardware_binding "$1" power_i2c 4a84000
    for usb_power_client in gauge:0071 charger:006a; do
        usb_power_binding=absent
        usb_power_seen=0
        for usb_power_node in "$1"/bus/platform/devices/4a84000.*/i2c-[0-9]*/*-"${usb_power_client#*:}"; do
            [ -d "$usb_power_node" ] || continue
            usb_power_seen=$((usb_power_seen + 1))
            if [ "$usb_power_seen" -gt 1 ]; then usb_power_binding=ambiguous; break; fi
            usb_power_binding=unbound
            [ ! -L "$usb_power_node/driver" ] || usb_power_binding=bound
        done
        printf 'binding_power_%s=%s\n' "${usb_power_client%:*}" "$usb_power_binding"
    done
    for usb_power_field in sm5602/capacity sm5602/voltage_now sm5602/cycle_count topaz-usb/online topaz-usb/status; do
        usb_power_path=$1/class/power_supply/$usb_power_field
        if [ ! -e "$usb_power_path" ]; then
            printf '%s_state=absent\n' "$usb_power_field"
            continue
        fi
        usb_power_value=$(head -c 24 "$usb_power_path" 2>/dev/null) || usb_power_value=''
        usb_power_valid=0
        case "$usb_power_field:$usb_power_value" in
            topaz-usb/status:Charging|topaz-usb/status:Discharging|topaz-usb/status:Full|topaz-usb/status:'Not charging')
                usb_power_valid=1 ;;
            topaz-usb/status:*|*:*[!0-9]*|*:|*:??????????*) ;;
            sm5602/capacity:*) [ "$usb_power_value" -gt 100 ] || usb_power_valid=1 ;;
            sm5602/voltage_now:*)
                if [ "$usb_power_value" -ge 1000000 ] && [ "$usb_power_value" -le 6000000 ]; then usb_power_valid=1; fi ;;
            sm5602/cycle_count:*) [ "$usb_power_value" -gt 65535 ] || usb_power_valid=1 ;;
            topaz-usb/online:0|topaz-usb/online:1) usb_power_valid=1 ;;
        esac
        if [ "$usb_power_valid" = 1 ]; then
            printf '%s=%s\n' "$usb_power_field" "$usb_power_value"
        else
            printf '%s_state=unreadable\n' "$usb_power_field"
        fi
    done
}

usb_hardware_snapshot() {
    printf '\nMobile hardware\n'
    for usb_hardware_class in ieee80211 bluetooth wwan remoteproc; do
        usb_hardware_count "$usb_hardware_class" "$1/class/$usb_hardware_class"/*
    done
    usb_hardware_count rpmsg "$1"/bus/rpmsg/devices/*
    usb_hardware_count soundwire "$1"/bus/soundwire/devices/*
    usb_remote_index=0
    for usb_remote_node in "$1"/class/remoteproc/*; do
        [ -d "$usb_remote_node" ] || continue
        [ "$usb_remote_index" -lt 16 ] || break
        usb_remote_state=$(head -c 24 "$usb_remote_node/state" 2>/dev/null) || usb_remote_state=unknown
        case "$usb_remote_state" in offline|suspended|running|crashed|deleted|attached|detached) ;;
            *) usb_remote_state=unknown ;; esac
        printf 'remoteproc%d_state=%s\n' "$usb_remote_index" "$usb_remote_state"
        usb_remote_index=$((usb_remote_index + 1))
    done
    printf '\nThermal and IIO\n'
    usb_hardware_count thermal_zones "$1"/class/thermal/thermal_zone[0-9]*
    usb_hardware_count iio_devices "$1"/bus/iio/devices/iio:device[0-9]*
    usb_thermal_index=0
    for usb_thermal_node in "$1"/class/thermal/thermal_zone[0-9]*; do
        [ -d "$usb_thermal_node" ] || continue
        [ "$usb_thermal_index" -lt 16 ] || break
        usb_thermal_driver=$(basename "$(readlink -f "$usb_thermal_node/device/driver" 2>/dev/null)")
        case "$usb_thermal_driver" in qcom-spmi-temp-alarm|qcom-tsens|tsens)
            usb_hardware_number "thermal${usb_thermal_index}_millidegrees" "$usb_thermal_node/temp" ;; esac
        usb_thermal_index=$((usb_thermal_index + 1))
    done
    printf '\nAudio\n'
    usb_hardware_count sound_cards "$1"/class/sound/card[0-9]*
    usb_hardware_count sound_control_devices "$1"/class/sound/controlC[0-9]*
    printf '\nHardware suppliers\n'
    for usb_supplier in gcc:1400000 spmi:1c40000 geni:4ac0000 smmu:c600000 \
        system_noc:1880000 config_noc:1900000 bimc:4480000 adsp:ab00000 \
        cdsp:b300000 modem:6080000 wlan:c800000 bluetooth_uart:4a8c000 \
        slimbus:a5c0000 slimbus_dma:a584000; do
        usb_hardware_binding "$1" "${usb_supplier%:*}" "${usb_supplier#*:}"
    done
    printf '\nHardware kernel events\n'
    for usb_event in thermal audio wifi bluetooth remoteproc firmware; do
        usb_event_line=$(grep -m 1 -E "^hardware_${usb_event}_errors=([0-9]|1[0-6])$" \
            "$2/kernel-debug.log" 2>/dev/null) || usb_event_line="hardware_${usb_event}_errors=unknown"
        printf '%s\n' "$usb_event_line"
    done
    grep -E '^hardware_probe=(thermal|audio|wifi|bluetooth|remoteproc) reason=(firmware|clock|regulator|power|iommu|irq|memory|timeout|probe|other) errno=(-[0-9]{1,4}|unknown)$|^hardware_probe_limited=1$' \
        "$2/kernel-debug.log" 2>/dev/null | head -n 21 || :
    for usb_radio_field in wlan_qmi_lookup wlan_fw_ready; do
        usb_radio_line=$(grep -m 1 -E "^$usb_radio_field=(observed|unknown)$" \
            "$2/kernel-debug.log" 2>/dev/null) || usb_radio_line="$usb_radio_field=unknown"
        printf '%s\n' "$usb_radio_line"
    done
}

usb_debug_service() {
    mkdir -p "$1/debug"
    chmod 755 "$1/debug"
    pid=''
    refresh_pid=''
    trap '[ -z "$pid" ] || kill "$pid" 2>/dev/null || :; [ -z "$refresh_pid" ] || kill "$refresh_pid" 2>/dev/null || :' EXIT
    trap 'exit 0' INT TERM
    while :; do
        if [ -z "$pid" ] || ! kill -0 "$pid" 2>/dev/null; then
            "$2" >>"$1/usb-debug-service.log" 2>&1 &
            pid=$!
        fi
        if [ -z "$refresh_pid" ] || ! kill -0 "$refresh_pid" 2>/dev/null; then
            (
                while :; do
                    write_status
                    write_debug_files
                    sleep 5
                done
            ) &
            refresh_pid=$!
        fi
        sleep 5
    done
}

usb_kernel_log() {
    # Preserve the one-time DT diagnostics even after the ring buffer wraps.
    if [ ! -s "$1/kernel-bindings.log" ]; then
        dmesg | grep -F 'ORCA Topaz' | head -n 64 | cut -c1-200 >"$1/kernel-bindings.log" || :
    fi
    cat "$1/kernel-bindings.log"
    dmesg | grep -E '^\[[^]]*\] ORCA_NATIVE_TOPAZ_(INIT|REJECT|ROOT_CHECKED)' |
        tail -n 12 | cut -c1-200 || :
    dmesg | grep -Ei 'dwc3|g_serial|udc|pm8941|qcom-pon|topaz-fts|sm5602|topaz-bq2589x|4a84000|cpufreq|1613000|spmi|simpledrm|adreno|gpu_cc|ubwc|a630_sqe|a610_zap|59a0000|drm.*(error|fail)|failed to get clocks' |
        grep -vF 'ORCA Topaz' | awk '
            /remote wakeup not configured/ { if (seen_usb++) next }
            /sm5602-battery.*: telemetry unavailable until gauge initialization and parameter version are valid$/ {
                if (seen_gauge++) next
            }
            { print }
        ' |
        tail -n 32 | cut -c1-200 || :
    dmesg | usb_hardware_errors
    dmesg | usb_hardware_failures
    dmesg | usb_radio_events
}

usb_log_snapshot() {
    sysfs=$1
    procfs=$2
    state=$3
    printf 'ORCA_USB_LOG_BEGIN\n'
    printf '\nKernel\n'
    cat "$procfs/sys/kernel/osrelease" 2>/dev/null || :
    printf '\nBoot\n'
    cat "$state/boot.log" 2>/dev/null || :
    printf '\nUFS root\n'
    # Never include block device identifiers, mount paths or user data.
    awk '$4 == "/" && $5 == "/" && $(NF-2) == "ext4" {
        split($6, flags, ",")
        if (flags[1] == "ro" || flags[1] == "rw") print "root=ext4", flags[1]
    }' "$procfs/self/mountinfo" 2>/dev/null || :
    for address in 4804000 4807000; do
        for device in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -L "$device/driver" ] || continue
            printf '%s %s\n' "$address" "$(basename "$(readlink -f "$device/driver")")"
        done
    done
    printf '\nUSB device controllers\n'
    for device in "$sysfs"/class/udc/*; do
        [ -d "$device" ] || continue
        printf '%s\n' "$(basename "$device")"
        for name in state current_speed maximum_speed; do
            [ -r "$device/$name" ] || continue
            printf '%s=' "$name"
            cat "$device/$name"
        done
    done
    usb_hardware_snapshot "$sysfs" "$state"
    usb_power_snapshot "$sysfs"
    printf '\nInput devices\n'
    for device in "$sysfs"/class/input/input*; do
        [ -r "$device/name" ] || continue
        cat "$device/name"
    done
    printf '\nCPU online\n'
    cat "$sysfs/devices/system/cpu/online" 2>/dev/null || :
    printf '\nCPU frequency policies\n'
    for policy in "$sysfs"/devices/system/cpu/cpufreq/policy*; do
        [ -d "$policy" ] || continue
        printf '%s\n' "$(basename "$policy")"
        for name in affected_cpus scaling_driver scaling_governor scaling_cur_freq cpuinfo_cur_freq; do
            [ -r "$policy/$name" ] || continue
            printf '%s=' "$name"
            cat "$policy/$name"
        done
    done
    printf '\nSystem time\n'
    date -u '+%Y-%m-%dT%H:%M:%SZ'
    if [ -r /var/lib/misc/openrc-shutdowntime ]; then
        printf 'saved_clock_epoch='
        stat -c %Y /var/lib/misc/openrc-shutdowntime
    fi
    printf '\nFramebuffer\n'
    for name in name virtual_size stride bits_per_pixel modes; do
        [ -r "$sysfs/class/graphics/fb0/$name" ] || continue
        printf '%s=' "$name"
        cat "$sysfs/class/graphics/fb0/$name"
    done
    printf '\nDRM interfaces\n'
    for node in "$sysfs"/class/drm/card[0-9] "$sysfs"/class/drm/renderD[0-9]*; do
        [ -d "$node" ] || continue
        printf '%s ' "$(basename "$node")"
        if [ -L "$node/device/driver" ]; then basename "$(readlink -f "$node/device/driver")"
        else printf 'driver unavailable\n'; fi
    done
    printf '\nGraphics driver bindings\n'
    for address in 5900000 596a000 5990000 59a0000; do
        for node in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -d "$node" ] || continue
            printf '%s ' "$(basename "$node")"
            if [ -L "$node/driver" ]; then basename "$(readlink -f "$node/driver")"
            else printf 'driver unavailable\n'; fi
        done
    done
    usb_gpu_snapshot "$sysfs"
    usb_thermal_snapshot "$sysfs"
    printf '\nNative session\n'
    cat "$state/native.log" 2>/dev/null || :
    grep -E 'linuxfb|DRM|Keys|GPU|ORCA firmware|ORCA device-local ZAP|^Radio |^Modem |^ORCA device-local modem' "$state/boot.log" 2>/dev/null | tail -n 20 || :
    grep -Ei '^ORCA graphics|EGL|GBM|failed to create|failed to load driver' "$state/gpu-startup.log" 2>/dev/null |
        tail -n 8 | cut -c1-200 || :
    grep -Ei 'DRM|dumb|flip|QPA|No usable|Could not' "$state/drm-startup.log" 2>/dev/null | tail -n 12 || :
    grep -E '^ORCA graphics' "$state/shell.log" 2>/dev/null | head -n 5 | cut -c1-200 || :
    grep -E '^ORCA (frames|present:|device keys|device volume|CPU|Firefox |Wayland )' "$state/shell.log" 2>/dev/null | tail -n 20 || :
    printf '\nTouch report counters\n'
    for device in "$sysfs"/bus/i2c/devices/*-0038; do
        [ -r "$device/stats" ] || continue
        cat "$device/stats"
    done
    printf '\nDeferred probes\n'
    cat "$sysfs/kernel/debug/devices_deferred" 2>/dev/null || :
    printf 'ORCA_USB_LOG_END\n'
}

usb_device_status() {
    sysfs=$1
    state=$2
    printf 'Diagnostik USB dan tombol\n'
    for address in 4ef8800 4e00000 1613000 1c40000; do
        for device in "$sysfs"/bus/platform/devices/"$address".*; do
            [ -d "$device" ] || continue
            printf '%s ' "$(basename "$device")"
            if [ -L "$device/driver" ]; then basename "$(readlink -f "$device/driver")"
            else printf 'driver belum terikat\n'; fi
        done
    done
    found=0
    for device in "$sysfs"/class/udc/*; do
        [ -r "$device/state" ] || continue
        found=1
        printf 'UDC '
        cat "$device/state"
    done
    [ "$found" = 1 ] || printf 'UDC belum tersedia\n'
    for device in "$sysfs"/class/input/input*; do
        [ -r "$device/name" ] || continue
        case $(cat "$device/name") in
            pm8941_pwrkey|pm8941_resin|gpio-keys|gpio_keys) cat "$device/name" ;;
        esac
    done
    if [ -r "$state/kernel-debug.log" ]; then
        grep -E 'binding rejected' "$state/kernel-debug.log" || :
        grep -E 'ORCA Topaz DT (keys|USB)' "$state/kernel-debug.log" | tail -n 20 || :
        grep -vE 'binding rejected|ORCA Topaz DT ' "$state/kernel-debug.log" | tail -n 8 || :
    fi
    grep -E 'linuxfb|DRM|Keys|GPU' "$state/boot.log" 2>/dev/null | tail -n 4 || :
}

if [ "${1:-}" = --library ]; then return 0; fi

[ "$(id -u)" = 0 ] && [ -f /etc/orca-topaz ] && [ -d /run/orca ] || exit 1
umask 077
if [ -d /sys/kernel/debug ]; then
    mount -t debugfs -o nosuid,nodev,noexec debugfs /sys/kernel/debug 2>/dev/null || :
fi
write_debug_files() {
    debug=/run/orca/debug
    mkdir -p "$debug"
    chmod 755 "$debug"
    {
        printf 'ORCA USB debug protocol 1\n'
        cat /etc/orca-release
        uname -r
        printf 'Uptime '
        cut -d ' ' -f 1 /proc/uptime
        cat /run/orca/device-status
    } >"$debug/status.tmp"
    usb_log_snapshot /sys /proc /run/orca >"$debug/snapshot.tmp"
    cat /run/orca/kernel-debug.log >"$debug/kernel.tmp"
    {
        grep -E '^GPU ' /run/orca/boot.log 2>/dev/null | tail -n 2 || :
        grep -E '^ORCA graphics' /run/orca/gpu-startup.log 2>/dev/null | tail -n 3 || :
        grep -E '^ORCA graphics' /run/orca/shell.log 2>/dev/null | head -n 5 || :
        grep -E '^ORCA (frames|present:|CPU)' /run/orca/shell.log 2>/dev/null | tail -n 24 || :
    } | cut -c1-200 >"$debug/frames.tmp"
    {
        printf 'Input devices\n'
        for input in /sys/class/input/input*; do
            [ -r "$input/name" ] || continue
            cat "$input/name"
            [ ! -r "$input/capabilities/key" ] || cat "$input/capabilities/key"
        done
        printf 'Input IRQ counters\n'
        grep -Ei 'spmi|pm8941|resin|fts|4a88000' /proc/interrupts 2>/dev/null | head -n 32 || :
        grep -E '^ORCA device (keys|volume)' /run/orca/shell.log 2>/dev/null | tail -n 12 || :
    } >"$debug/input.tmp"
    for name in status snapshot kernel frames input; do
        chmod 644 "$debug/$name.tmp"
        mv "$debug/$name.tmp" "$debug/$name"
    done
}
write_status() {
    usb_kernel_log /run/orca >/run/orca/kernel-debug.log
    usb_device_status /sys /run/orca >/run/orca/device-status.tmp
    chmod 644 /run/orca/device-status.tmp
    mv /run/orca/device-status.tmp /run/orca/device-status
}
if [ "${1:-}" = --status ]; then
    write_status
    write_debug_files
    exit 0
fi
usb_debug_service /run/orca /sbin/orca-usb-debug
