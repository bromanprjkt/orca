#!/system/bin/sh
# Read selected Android properties only. Do not read the binary FDT, bootargs or event streams.
for key in flash.locked vbmeta.device_state verifiedbootstate dtb_idx dtbo_idx; do
    printf 'BOOT_PROP %s %s\n' "$key" "$(getprop "ro.boot.$key")"
done
for key in virtual_size stride bits_per_pixel; do
    file=/sys/class/graphics/fb0/$key
    if [ -r "$file" ]; then printf 'BOOT_PROP %s %s\n' "$key" "$(cat "$file")"; fi
done

dt=/sys/firmware/devicetree/base
if [ ! -r "$dt/compatible" ]; then dt=/proc/device-tree; fi
read_node() {
    node=$1
    shift
    [ -d "$dt$node" ] && [ -r "$dt$node" ] || return 0
    printf 'BOOT_NODE %s\n' "$node"
    for key in status "$@"; do
        file=$dt$node/$key
        [ -f "$file" ] || continue
        if ! bytes=$(od -An -v -tx1 -N 4097 "$file" 2>/dev/null); then
            printf 'BOOT_UNREADABLE %s %s\n' "$node" "$key"
            continue
        fi
        printf 'BOOT_DT %s %s %s\n' "$node" "$key" "$(printf '%s' "$bytes" | tr -d ' \n')"
    done
}
if [ -r "$dt/compatible" ]; then
    read_node / compatible qcom,msm-id qcom,board-id '#address-cells' '#size-cells'
    read_node /reserved-memory '#address-cells' '#size-cells'
    read_node /chosen '#address-cells' '#size-cells'
    for path in "$dt"/memory "$dt"/memory@*; do
        read_node "${path#"$dt"}" device_type reg
    done
    for path in "$dt"/reserved-memory/*; do
        read_node "${path#"$dt"}" reg phandle
    done
    for path in "$dt"/chosen/framebuffer@*; do
        read_node "${path#"$dt"}" compatible width height stride format reg memory-region
    done
fi
printf 'ORCA_BOOT_READ_COMPLETE\n'
