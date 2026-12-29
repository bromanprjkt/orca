"""Inspect a single flattened Topaz device tree offline. Never authorize a device boot."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

# Panel size and wiring from the SM5602 pair and the Android inventory. The
# compatible strings below are from the drivers selected in Linux 7.3.11.
EDT = {"focaltech,ft3518", "focaltech,ft5426", "focaltech,ft5452", "focaltech,ft6236",
       "focaltech,ft8201", "focaltech,ft8716", "focaltech,ft8719"}
FORMATS = {"a8r8g8b8": 4, "x8r8g8b8": 4, "a8b8g8r8": 4, "x8b8g8r8": 4, "r5g6b5": 2}
MAX_DTB = 2 * 1024 ** 2
SPLASH = (0x5c000000, 0x5cf00000)


def khaje_ids(cells):
    if (not isinstance(cells, list) or len(cells) not in (2, 4)
            or any(type(cell) is not int for cell in cells)):
        return False
    pairs = [tuple(cells[index:index + 2]) for index in range(0, len(cells), 2)]
    return (len(set(pairs)) == len(pairs) and (518, 0x10000) in pairs
            and set(pairs) <= {(518, 0x10000), (586, 0x10000)})


def regions(cells):
    if (not cells or len(cells) % 4
            or any(type(cell) is not int or not 0 <= cell < 1 << 32 for cell in cells)):
        raise ValueError("expected 64-bit address and size pairs")
    ranges = []
    for i in range(0, len(cells), 4):
        high, low, size_high, size_low = cells[i:i + 4]
        start, size = (high << 32) | low, (size_high << 32) | size_low
        # Both the start and the exclusive end must fit in phys_addr_t.
        if size == 0 or start + size >= 1 << 64:
            raise ValueError("invalid address range")
        ranges.append((start, start + size))
    ranges.sort()
    if any(right[0] < left[1] for left, right in zip(ranges, ranges[1:])):
        raise ValueError("overlapping ranges")
    return ranges


def framebuffer(props, reserved, *, location=None, address=None):
    if not props or props.get("width") != [1080] or props.get("height") != [2400]:
        return False
    bpp = FORMATS.get(props.get("format"))
    stride = props.get("stride", [])
    if not bpp or len(stride) != 1 or stride[0] < 1080 * bpp or stride[0] % bpp:
        return False
    if "memory-region" not in props:
        location = props.get("reg")
    try:
        (start, end), = regions(location)
    except ValueError:
        return False
    return ((address is None or start == address) and stride[0] * 2400 <= end - start
            and any(a <= start and end <= b for a, b in reserved))


def read_nodes(data):
    # Optional host dependency. Normal builds and the pure validation tests need no libfdt.
    import libfdt
    if len(data) < 40 or len(data) > MAX_DTB or struct.unpack_from(">I", data, 4)[0] != len(data):
        raise ValueError("expected exactly one ARM64 DTB, at most 2 MiB")
    raw = bytearray(data)
    if libfdt.fdt_check_full(raw, len(raw)) != 0:
        raise ValueError("malformed flattened device tree")
    tree = libfdt.Fdt(raw)
    nodes = {}
    index = depth = -1
    while True:
        index, depth = tree.next_node(index, depth, libfdt.QUIET_NOTFOUND)
        if index < 0 or depth < 0:
            break
        path = tree.get_path(index)
        if path in nodes or depth > 64:
            raise ValueError("duplicate or excessively nested DT node")
        props = nodes[path] = {}
        for key in ("compatible", "status", "device_type", "method", "format", "reg", "qcom,msm-id",
                    "qcom,board-id", "#address-cells", "#size-cells", "width", "height", "stride", "memory-region",
                    "phandle", "touchscreen-size-x", "touchscreen-size-y", "interrupts-extended"):
            value = tree.getprop(index, key, libfdt.QUIET_NOTFOUND)
            if value == -1:
                continue
            if key == "compatible":
                props[key] = value.as_stringlist()
            elif key in ("status", "device_type", "method", "format"):
                props[key] = value.as_str()
            else:
                props[key] = value.as_uint32_list()
    return nodes


def inspect(nodes):
    root = nodes["/"]

    def enabled(path):
        while path:
            if path not in nodes or nodes[path].get("status", "okay") not in ("ok", "okay"):
                return False
            if path == "/":
                break
            path = path.rpartition("/")[0] or "/"
        return True

    def compatible(path, name):
        return name in nodes.get(path, {}).get("compatible", [])

    def geometry(node):
        return node.get("#address-cells") == [2] and node.get("#size-cells") == [2]

    def collect(pattern, memory=False):
        cells = []
        for path, props in nodes.items():
            if not re.fullmatch(pattern, path) or not enabled(path):
                continue
            if memory and (props.get("device_type") != "memory" or not props.get("reg")):
                return []
            if "reg" in props and (not props["reg"] or len(props["reg"]) % 4):
                return []
            cells.extend(props.get("reg", []))
        try:
            return regions(cells)
        except ValueError:
            return []

    memory = collect(r"/memory(?:@[^/]+)?", memory=True) if geometry(root) else []
    reserved = collect(r"/reserved-memory/[^/]+") if geometry(nodes.get("/reserved-memory", {})) else []
    # The splash may lie outside usable Linux RAM. Require a dedicated region
    # instead of treating arbitrary firmware or modem reservations as scanout.
    display_ranges = collect(r"/reserved-memory/(?:framebuffer|display|splash(?:[_-]region)?)(?:@[\da-fA-F]+)?")

    def resolve(handle):
        if len(handle) != 1 or handle[0] in (0, 0xffffffff):
            return None
        targets = [p for p, node in nodes.items() if node.get("phandle") == handle]
        return targets[0] if len(targets) == 1 and enabled(targets[0]) else None

    def check_display(path):
        props = nodes[path]
        location = None
        if "memory-region" in props:
            # simpledrm prefers the phandle over reg. Never fall back on unresolved handles.
            target = resolve(props["memory-region"])
            if not target or not re.fullmatch(r"/reserved-memory/[^/]+", target):
                return False
            location = nodes[target].get("reg")
        return framebuffer(props, display_ranges, location=location, address=int(path.split("@")[-1], 16))

    displays = [p for p in nodes if re.fullmatch(r"/chosen/framebuffer@[0-9a-fA-F]{1,16}", p)
                and enabled(p) and compatible(p, "simple-framebuffer")]
    nfc = [p for p in nodes if re.fullmatch(r"/soc/[^/]+/i2c@4a90000/[^/]+@0?8", p)
           and compatible(p, "st,st21nfc") and nodes[p].get("reg") == [8]]
    touch = [p for p in nodes if re.fullmatch(r"/soc/[^/]+/i2c@4a88000/[^/]+@38", p)
             and nodes[p].get("reg") == [0x38]]
    bus = touch[0].rpartition("/")[0] if len(touch) == 1 else ""
    ts = nodes[touch[0]] if bus else {}
    irq = ts.get("interrupts-extended", [])
    irq_valid = irq[1:] == [80, 2] and compatible(resolve(irq[:1]), "qcom,khaje-pinctrl")
    driver = None
    if len(ts.get("compatible", [])) == 1 and EDT.intersection(ts["compatible"]):
        driver = "edt_ft5x06"
    elif (ts.get("compatible") == ["xiaomi,topaz-fts"] and ts.get("touchscreen-size-x") == [10800]
          and ts.get("touchscreen-size-y") == [24000]):
        driver = "topaz-fts"
    checks = dict(khaje=compatible("/", "qcom,khaje"), msm_id=khaje_ids(root.get("qcom,msm-id")),
                  board_id=root.get("qcom,board-id") == [0x30022, 0], st21_wiring=len(nfc) == 1,
                  psci=compatible("/psci", "arm,psci-1.0") and enabled("/psci") and nodes["/psci"].get("method") == "smc",
                  gic_v3=any(compatible(p, "arm,gic-v3") and enabled(p) for p in nodes),
                  memory=bool(memory), reserved_memory=bool(reserved),
                  simple_framebuffer=bool(reserved) and len(displays) == 1 and geometry(nodes["/chosen"])
                  and check_display(displays[0]),
                  geni_i2c=compatible(bus, "qcom,geni-i2c") and enabled(bus),
                  touch=driver is not None and irq_valid and enabled(touch[0]))
    return dict(checks=checks, missing=[k for k, ok in checks.items() if not ok],
                ram_ranges=len(memory), ram_bytes=sum(end - start for start, end in memory),
                reserved_ranges=len(reserved), reference_splash_reserved=SPLASH in reserved and SPLASH in display_ranges,
                touch_binding=driver or "UNKNOWN",
                implementation="IMPLEMENTED", verification="INTEGRATION_TESTED", device="NOT_TESTED",
                active_tree="UNKNOWN", physical_test="BLOCKED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dtb", type=Path, help="single local DTB after applying overlays")
    args = parser.parse_args()
    try:
        import libfdt
    except ImportError:
        sys.exit("Install the Python bindings of dtc (libfdt) for offline DTB checks")
    try:
        if not args.dtb.is_file() or args.dtb.is_symlink() or args.dtb.stat().st_size > MAX_DTB:
            raise ValueError("expected a regular DTB file up to 2 MiB")
        data = args.dtb.read_bytes()
        result = inspect(read_nodes(data))
    except (OSError, ValueError, struct.error, libfdt.FdtException) as exc:
        sys.exit(str(exc))
    result["dtb_sha256"] = hashlib.sha256(data).hexdigest()
    print(json.dumps(result, indent=2, sort_keys=True))
    sys.exit(2 if result["missing"] else 0)
