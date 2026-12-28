"""Read pinned Git objects for the Topaz comparison. No checkout or ROM binaries."""

import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
DEVICE = ROOT / "device/xiaomi/redmi-note-12-4g/kernel"
PINS = json.loads((DEVICE / "sources.json").read_text())
GKI = "arch/arm64/configs/gki_defconfig"
FRAGMENT = "arch/arm64/configs/vendor/topaz_GKI.config"
MODULES = "modules.list.msm.topaz"
LINKS = {
    "include/dt-bindings/arm/msm/qcom_dma_heap_dt_constants.h": "../../../linux/qcom_dma_heap_dt_constants.h",
    "include/dt-bindings/input/linux-event-codes.h": "../../uapi/linux/input-event-codes.h",
}


def selected(name, path):
    if name in ("shelby", "sd685"):
        return path in {"BoardConfig.mk", "device.mk", "README.md"}
    if name == "modules":
        return path in {"modules/ramdisk/modules.load", "modules/vendor/modules.load",
                        "modules/system/modules.load", "modules/ramdisk/modules.load.recovery"}
    if name in ("dts", "tnf_dts"):
        return bool(re.fullmatch(r"qcom/(?:(?:display/display|audio|camera|bt|wlan)/)?[^/]+\.dtsi?", path))
    if name == "tnf_modules":
        return path in {"qcom/opensource/" + item for item in (
            "display-drivers/msm/msm_drv.c", "display-drivers/msm/Kbuild", "display-drivers/Kbuild",
            "touch-drivers/Kbuild", "touch-drivers/Makefile", "touch-drivers/focaltech_touch/focaltech_core.c",
            "touch-drivers/goodix_berlin_driver/goodix_brl_i2c.c", "touch-drivers/goodix_berlin_driver/goodix_ts_core.c",
            "graphics-kernel/kgsl.c", "graphics-kernel/Kbuild", "wlan/qcacld-3.0/Kbuild",
            "audio-kernel/Kbuild", "bt-kernel/Kbuild", "camera-kernel/Kbuild")}
    if name not in ("codelinaro", "xiaomi", "google", "zepharo"):
        raise ValueError("unknown source")
    if path in ("Makefile", GKI):
        return True
    if name == "google":
        return False
    if name == "zepharo" and path in ("arch/arm64/configs/khaje-stock_defconfig", "build.config.msm.topaz"):
        return True
    if path in (MODULES, FRAGMENT, *LINKS):
        return True
    return (path.startswith(("scripts/", "arch/arm64/tools/", "include/dt-bindings/"))
            or path in ("include/linux/qcom_dma_heap_dt_constants.h", "include/uapi/linux/input-event-codes.h")
            or bool(re.search(r"(^|/)(Kconfig|Makefile|Kbuild)(\.[^/]*)?$", path))
            or bool(re.fullmatch(r"drivers/power/supply/(?:nopmi/[\w-]+|nopmi_chg\w*|pd_policy_manager)\.[ch]", path))
            or path in ("drivers/usb/typec/tcpc/tcpc_rt1711h.c", "drivers/thermal/mi_thermal_interface.c",
                        "drivers/scsi/ufs/ufs-qcom.c", "drivers/usb/dwc3/dwc3-msm-core.c",
                        "drivers/i2c/busses/i2c-msm-geni.c", "drivers/thermal/qcom/msm-tsens.c")
            or bool(re.fullmatch(r"drivers/(clk/qcom|pinctrl/qcom|phy/qualcomm)/[^/]*-khaje\.c", path)))


def git(directory, *args, data=None):
    env = dict(os.environ, GIT_NO_LAZY_FETCH="1", GIT_TERMINAL_PROMPT="0", GIT_NO_REPLACE_OBJECTS="1")
    return subprocess.check_output(["git", "-C", directory, *args], env=env, input=data, timeout=300)


def materialize(name, cache, destination, fetch):
    pin = PINS[name]
    if not (re.fullmatch(r"[a-zA-Z0-9_.-]+/[a-zA-Z0-9_.-]+", pin["repository"])
            and re.fullmatch(r"[0-9a-f]{40}", pin["commit"])):
        raise ValueError("invalid Git pin")
    directory = cache / name
    revision = pin["commit"]
    url = f"https://github.com/{pin['repository']}.git"
    if fetch:
        if not directory.exists():
            directory.mkdir(parents=True)
            git(directory, "init", "--bare", "--quiet")
            git(directory, "remote", "add", "origin", url)
            git(directory, "config", "remote.origin.promisor", "true")
            git(directory, "config", "remote.origin.partialclonefilter", "blob:none")
        if git(directory, "remote", "get-url", "origin").decode().strip() != url:
            raise ValueError("incorrect cache origin")
        git(directory, "fetch", "--quiet", "--no-tags", "--depth=1", "--filter=blob:none", "origin", revision)
    tree = git(directory, "ls-tree", "-rz", revision).decode().split("\0")
    entries = {}
    for line in filter(None, tree):
        meta, path = line.split("\t", 1)
        mode, kind, oid = meta.split()
        if kind != "blob" or not selected(name, path):
            continue
        if mode == "120000" and path not in LINKS:
            continue
        if Path(path).is_absolute() or ".." in Path(path).parts:
            raise ValueError("unsafe Git path")
        entries[path] = (mode, oid)
    request = "".join(oid + "\n" for mode, oid in entries.values()).encode()
    if fetch:
        missing = {line.split()[0] for line in git(directory, "cat-file", "--batch-check", data=request).splitlines()
                   if line.endswith(b" missing")}
        if missing:
            git(directory, "fetch", "--quiet", "--no-tags", "--no-write-fetch-head", "--recurse-submodules=no",
                "--filter=blob:none", "--stdin", "origin", data=b"\n".join(sorted(missing)) + b"\n")
    # One batch per repository keeps source preparation practical on a two-core host.
    batch = git(directory, "cat-file", "--batch", data=request)
    pos = 0
    for path, (mode, oid) in entries.items():
        end = batch.index(b"\n", pos)
        header = batch[pos:end].decode().split()
        if header[:2] != [oid, "blob"]:
            raise ValueError(f"missing {name}/{path}, populate the cache with --fetch")
        pos = end + 1 + int(header[2])
        data = batch[end + 1:pos]
        pos += 1
        target = destination / path
        target.parent.mkdir(parents=True, exist_ok=True)
        if mode == "120000":
            if data.decode() != LINKS[path]:
                raise ValueError("unexpected DT header link")
            target.symlink_to(LINKS[path])
        else:
            target.write_bytes(data)
            if mode == "100755":
                target.chmod(0o755)
    return {line.split("\t", 1)[1] for line in filter(None, tree)}
