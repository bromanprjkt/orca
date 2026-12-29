"""Check observed Topaz wiring over an already authorized USB ADB connection. Read-only."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

from kernel_config import parse_config
import topaz_dtb

ROOT = Path(__file__).resolve().parents[2]
DEVICE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel"
PROFILE = json.loads((DEVICE / "zepharo-r10.json").read_text())
# Match the MMIO controller as well as the address. Linux adapter numbering can change.
I2C = {"sm5602": ("4a84000", "0071"), "fts_ts": ("4a88000", "0038"),
       "st21nfc": ("4a90000", "0008"), "usb_type_c": ("4a84000", "004e"),
       "bq2589x-1": ("4a84000", "006a"), "ln8000_charger": ("4a84000", "0051"),
       "sc8551-charger": ("4a84000", "0066"), "fsa4480-driver": ("4a84000", "0042"),
       "aw87xxx_pa": ("4a84000", "0059")}
IDENTITY = {"ro.product.model": "23021RAA2Y", "ro.product.device": "topaz", "ro.boot.hwname": "topaz",
            "ro.boot.product.hardware.sku": "m7n", "ro.boot.hwc": "Global",
            "ro.board.platform": "bengal", "ro.soc.model": "SM6225", "soc_id": "518", "revision": "1.0",
            "machine": "KHAJE", "hw_platform": "IDP", "sku": "KHAJE-1-AD"}
FLAGS = "PID_NS USER_NS SYSVIPC DEVTMPFS ANDROID_BINDER_IPC ANDROID_BINDERFS CGROUPS MEMCG PSI ZRAM SWAP DRM_MSM SCSI_UFS_QCOM".split()


BOOT_INVENTORY = Path(__file__).with_name("topaz_boot.sh")
BOOT_VALUES = {"flash.locked": r"[01]", "vbmeta.device_state": r"locked|unlocked",
               "verifiedbootstate": r"green|orange|yellow|red", "dtb_idx": r"[0-9]{1,5}",
               "dtbo_idx": r"[0-9]{1,5}(?:,[0-9]{1,5}){0,7}", "virtual_size": r"[0-9]{1,5},[0-9]{1,5}",
               "stride": r"[0-9]{1,6}", "bits_per_pixel": r"16|24|32"}


def read_usb(boot=False):
    # No device enumeration, bulk property list, block devices, register reads or event streams.
    command = """
for k in %s ro.product.vendor.device; do
    echo "$k=$(getprop "$k")"
done
for k in %s; do echo "$k=$(cat /sys/devices/soc0/$k)"; done
echo "kernel=$(uname -r)"
for link in /sys/bus/i2c/drivers/*/*-00*; do
    if [ -L "$link" ]; then echo "$link $(readlink "$link")"; fi
done
for link in /sys/bus/platform/drivers/fpc1020/* /sys/bus/platform/drivers/goodix_fp/*; do
    if [ -L "$link" ]; then
        case "$(readlink "$link")" in
            */devices/platform/*) echo "fingerprint_driver=$(basename "$(dirname "$link")")" ;;
        esac
    fi
done
if [ -r /proc/config.gz ]; then
    zcat /proc/config.gz | grep -E '^(# )?CONFIG_(%s)(=| )'
fi
""" % (" ".join(k for k in IDENTITY if k.startswith("ro.")),
       " ".join(k for k in IDENTITY if not k.startswith("ro.")), "|".join(FLAGS))
    if boot:
        command += BOOT_INVENTORY.read_text()
    command += "\necho ORCA_READ_COMPLETE\n"
    result = subprocess.run(["adb", "-d", "shell", command], capture_output=True, text=True, timeout=30)
    end = ("\nORCA_BOOT_READ_COMPLETE" if boot else "") + "\nORCA_READ_COMPLETE"
    if result.returncode or not result.stdout.rstrip().endswith(end):
        raise ValueError("cannot read Topaz evidence from one authorized USB device")
    return result.stdout


def boot_evidence(text):
    """Keep only typed properties and aggregate checks, never raw device-tree bytes."""
    props = {key: "UNKNOWN" for key in BOOT_VALUES}
    nodes = {}
    complete = True
    seen = set()
    for line in text.splitlines():
        if not line.startswith("BOOT_"):
            continue
        fields = line.split()
        if fields[0] == "BOOT_PROP":
            if len(fields) >= 2 and fields[1] in props:
                key = fields[1]
                valid = len(fields) == 3 and key not in seen and re.fullmatch(BOOT_VALUES[key], fields[2])
                props[key] = fields[2] if valid else "UNKNOWN"
                seen.add(key)
            continue
        if fields[0] == "BOOT_NODE" and len(fields) == 2 and fields[1] not in nodes:
            nodes[fields[1]] = {}
            continue
        if len(fields) != 4 or fields[0] != "BOOT_DT" or fields[1] not in nodes:
            complete = False
            continue
        _, path, key, raw = fields
        if key in nodes[path] or not re.fullmatch(r"(?:[0-9a-f]{2}){1,4096}", raw):
            complete = False
            continue
        data = bytes.fromhex(raw)
        if key in ("compatible", "device_type", "format", "status"):
            if not data.endswith(b"\0") or not data.isascii():
                complete = False
                continue
            names = data[:-1].decode("ascii").split("\0")
            if key != "compatible" and len(names) != 1:
                complete = False
                continue
            nodes[path][key] = names if key == "compatible" else names[0]
        elif len(data) % 4 == 0:
            nodes[path][key] = [cell for cell, in struct.iter_unpack(">I", data)]
        else:
            complete = False
    result = dict(android=props, device_tree="UNKNOWN", orca_boot="NOT_TESTED", physical_test="BLOCKED")
    if complete and nodes.get("/", {}).get("compatible"):
        summary = topaz_dtb.inspect(nodes)
        checks = {key: summary["checks"][key] for key in ("khaje", "msm_id", "board_id", "memory",
                                                         "reserved_memory", "simple_framebuffer")}
        result["device_tree"] = dict(checks=checks, ram_ranges=summary["ram_ranges"],
                                     ram_bytes=summary["ram_bytes"] if checks["memory"] else "UNKNOWN",
                                     reserved_ranges=summary["reserved_ranges"],
                                     reference_splash_reserved=summary["reference_splash_reserved"])
    return result


def inspect(text):
    lines = text.splitlines()

    def matches(key, expected):
        return [line for line in lines if line.startswith(key + "=")] == [key + "=" + expected]

    identity = {k: matches(k, v) for k, v in IDENTITY.items()}
    vendor = next((name for name in ("tapas", "topaz") if matches("ro.product.vendor.device", name)), "UNKNOWN")
    devices = {name: [] for name in I2C}
    for line in lines:
        link = re.fullmatch(r"/sys/bus/i2c/drivers/([^/]+)/(\d+)-([0-9a-f]{4}) [^ ]*/([0-9a-f]+)\.i2c/i2c-\2/\2-\3", line)
        if link and link[1] in devices:
            devices[link[1]].append((link[4], link[3]))
    wiring = {name: paths == [I2C[name]] for name, paths in devices.items()}
    # This Topaz ROM also uses the non-NFC sibling's name in vendor properties.
    # Require independent product, boot, SKU and controller evidence for either name.
    topaz_nfc = all(identity.values()) and wiring["st21nfc"]
    vendor_conflict = vendor == "UNKNOWN" or (vendor == "tapas" and not topaz_nfc)
    options = [line for line in lines if re.fullmatch(r"(?:# CONFIG_\w+ is not set|CONFIG_\w+=[ymn])", line)]
    config = parse_config("\n".join(options)) if options else {}
    fingerprint = next((name for name in ("fpc1020", "goodix_fp") if matches("fingerprint_driver", name)),
                       "UNKNOWN")
    return dict(evidence="OBSERVED_ON_DEVICE", identity=identity, vendor_device=vendor,
                variant="topaz" if topaz_nfc and not vendor_conflict else "UNKNOWN",
                vendor_conflict=vendor_conflict, zepharo_r10_release=matches("kernel", PROFILE["release"]),
                i2c_matches=wiring, running_config={key: config.get(key, "UNKNOWN") for key in FLAGS},
                fingerprint_driver=fingerprint, orca_fingerprint="NOT_TESTED",
                orca_boot="NOT_TESTED", orca_hardware="NOT_TESTED")


def check_reference(report, tree):
    for path, expected in PROFILE["reference_sha256"].items():
        if hashlib.sha256((tree / path).read_bytes()).hexdigest() != expected:
            raise ValueError(f"unrecognized Zepharo input: {path}")
    defaults = parse_config((tree / "arch/arm64/configs/unified_defconfig").read_text())
    return {k: defaults.get(k, "UNKNOWN") for k in report["running_config"]}


def check_overlay(comparison):
    pins = json.loads((DEVICE / "sources.json").read_text())
    if any(comparison["pins"][key] != pins[key] for key in ("tnf_dts", "zepharo")):
        return False
    # Both reference variants can match 518. Compare the paired board/display
    # overlays and the NFC binding without claiming the phone loaded either DT.
    for name, board, nfc in (("topaz-sm5602", 0x30022, True), ("tapas-sm5602", 0x20022, False)):
        candidate = comparison["zepharo"]["tnf"][name]
        compatible = set(candidate.get("compatible", []))
        if (candidate["merged"] is not True or candidate["common_msm_ids"] != [int(IDENTITY["soc_id"])]
                or any(candidate[k]["board_id"] != [board, 0] for k in ("board", "display"))
                or not {"sm,sm5602", "focaltech,fts"} <= compatible
                or ("st,st21nfc" in compatible) != nfc):
            return False
    return True


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", required=True, action="store_true", help="read the connected USB device")
    parser.add_argument("--boot", action="store_true", help="also inspect selected Android boot, DT and fb0 metadata")
    parser.add_argument("--comparison", type=Path, help="comparison.json from topaz.py --resolve")
    parser.add_argument("--reference", type=Path, help="local Zepharo R10 reference checkout")
    args = parser.parse_args()
    try:
        evidence = read_usb(args.boot)
        result = inspect(evidence)
        if args.boot:
            result["boot_inventory"] = boot_evidence(evidence)
        if args.reference:
            result["zepharo_defaults"] = check_reference(result, args.reference)
        if args.comparison:
            result["reference_overlay"] = check_overlay(json.loads(args.comparison.read_text()))
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as exc:
        sys.exit(str(exc))
    print(json.dumps(result, sort_keys=True, indent=2))
    if args.boot:
        tree = result["boot_inventory"]["device_tree"]
        if tree == "UNKNOWN" or not all(tree["checks"].values()):
            sys.exit(2)
    if (result["variant"] != "topaz" or not result["zepharo_r10_release"]
            or not all(result["i2c_matches"].values()) or result.get("reference_overlay") is False
            or "UNKNOWN" in result["running_config"].values()):
        sys.exit(2)
