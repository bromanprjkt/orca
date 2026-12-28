"""Report evidence from kernel config files, without assuming Kconfig defaults."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/defconfigs.json"
CHECKS = {
    "ram_init": "ARM64 BLK_DEV_INITRD RD_GZIP BINFMT_ELF BINFMT_SCRIPT PROC_FS SYSFS TMPFS DEVTMPFS",
    "display_input": "DRM DRM_MSM INPUT_EVDEV INPUT_TOUCHSCREEN",
    "topaz": "ARCH_QCOM ARCH_KHAJE PINCTRL_MSM PINCTRL_KHAJE SM_GCC_KHAJE SM_DISPCC_KHAJE SM_GPUCC_KHAJE SM_DEBUGCC_KHAJE",
    "storage": "SCSI_UFSHCD SCSI_UFS_QCOM PHY_QCOM_UFS PHY_QCOM_UFS_V4 PHY_QCOM_QMP_UFS",
    "memory": "SWAP ZRAM ZSMALLOC MEMCG PSI",
    "mdev_hotplug": "UEVENT_HELPER",
    "binder": "ANDROID_BINDER_IPC ANDROID_BINDERFS",
    "container": "NAMESPACES PID_NS IPC_NS UTS_NS NET_NS CGROUPS SECCOMP SECCOMP_FILTER",
    "image_and_network": "BLK_DEV_LOOP FUSE_FS OVERLAY_FS VETH BRIDGE NETFILTER",
}


def parse_config(text):
    values = {}
    for line in text.splitlines():
        match = re.fullmatch(r"CONFIG_(\w+)=(.*)", line)
        disabled = re.fullmatch(r"# CONFIG_(\w+) is not set", line)
        if not match and not disabled:
            continue
        key, value = match.groups() if match else (disabled[1], "n")
        if key in values and values[key] != value:
            raise ValueError(f"conflicting definitions for CONFIG_{key}")
        values[key] = value
    if not values:
        raise ValueError("no kernel options found")
    return values


def report(data):
    config = parse_config(data.decode())
    checks = {}
    for role, options in CHECKS.items():
        checks[role] = {key: config.get(key, "UNKNOWN") for key in options.split()}
    missing = [key for group in ("binder", "container") for key, value in checks[group].items()
               if value == "n"]
    return {"sha256": hashlib.sha256(data).hexdigest(), "flags": checks,
            "disabled_prerequisites": missing, "android_runtime": "BLOCKED" if missing else "NOT_TESTED",
            "device": "NOT_TESTED"}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument("--sources", action="store_true", help="check pinned public GKI defconfigs")
    choice.add_argument("--config", type=Path, help="check a local plain text kernel config")
    args = parser.parse_args()
    if args.sources:
        sys.path.insert(0, str(ROOT / "scripts/build"))
        from alpine_sysroot import fetch
        results = {source["url"]: report(fetch(source)) for source in json.loads(SOURCES.read_text())}
    else:
        if not args.config.is_file() or args.config.stat().st_size > 2_000_000:
            parser.error("expected a regular config file of at most 2 MB")
        results = {args.config.name: report(args.config.read_bytes())}
    print(json.dumps(results, indent=2))
    if any(item["disabled_prerequisites"] for item in results.values()):
        sys.exit(2)
