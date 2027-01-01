"""Compare Topaz sources and resolve Kconfig and DT inputs without building a kernel."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from kernel_config import parse_config, report

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "build"))
from toolchain import LOCK, ROOT, digest_files
from topaz_sources import DEVICE, FRAGMENT, GKI, MODULES, PINS, materialize

INPUTS = [Path(__file__).resolve(), ROOT / "scripts/build/topaz_sources.py", ROOT / "scripts/build/toolchain.py",
          ROOT / "scripts/validation/kernel_config.py", LOCK, DEVICE / "userspace.config", DEVICE / "sources.json",
          DEVICE / "khaje-ci.config", DEVICE / "defconfigs.json"]
IIO = Path("dt-bindings/iio/qti_power_supply_iio.h")

DRIVERS = {
    "drivers/clk/qcom/gcc-khaje.c": "SM_GCC_KHAJE",
    "drivers/clk/qcom/dispcc-khaje.c": "SM_DISPCC_KHAJE",
    "drivers/clk/qcom/gpucc-khaje.c": "SM_GPUCC_KHAJE",
    "drivers/clk/qcom/debugcc-khaje.c": "SM_DEBUGCC_KHAJE",
    "drivers/pinctrl/qcom/pinctrl-khaje.c": "PINCTRL_KHAJE",
    "drivers/phy/qualcomm/phy-qcom-ufs-qmp-v4-khaje.c": "PHY_QCOM_UFS_V4",
}
ZEPHARO_DRIVERS = {
    "drivers/power/supply/nopmi/bq2589x_charger.c": "BQ2589X_CHARGER",
    "drivers/power/supply/nopmi/ln8000_charger.c": "LN8000_CHARGER",
    "drivers/power/supply/nopmi/sc8551_charger.c": "CHARGER_SC8551",
    "drivers/power/supply/nopmi/sm5602_fg.c": "FG_SM5602",
    "drivers/power/supply/nopmi/qcom-pmic-voter.c": "QCOM_PMIC_VOTER",
    "drivers/power/supply/nopmi_chg.c": "NOPMI_CHARGER",
    "drivers/power/supply/pd_policy_manager.c": "CHARGER_PD_POLICY",
    "drivers/usb/typec/tcpc/tcpc_rt1711h.c": "TCPC_RT1711H",
    "drivers/usb/dwc3/dwc3-msm-core.c": "USB_DWC3_MSM",
    "drivers/thermal/mi_thermal_interface.c": "MI_THERMAL_INTERFACE",
    "drivers/thermal/qcom/msm-tsens.c": "THERMAL_TSENS_LEGACY",
    "drivers/i2c/busses/i2c-msm-geni.c": "I2C_MSM_GENI",
    "drivers/scsi/ufs/ufs-qcom.c": "SCSI_UFS_QCOM",
}
COMPOSITE = {"nopmi_chg": "nopmi-chg", "dwc3-msm-core": "dwc3-msm", "ufs-qcom": "ufs_qcom",
             "msm-tsens": "msm-tsens-driver"}
CANDIDATES = ("xiaomi", "codelinaro", "zepharo")
TREES = {"base": "khaje", "board": "topaz-khaje-idp-nopmi-overlay",
         "display": "display/display/topaz-khaje-sde-display-idp-nopmi-overlay"}
TNF_VARIANTS = ("topaz", "topaz-sm5602", "tapas-sm5602")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def delta(expected, actual):
    return {k: {"requested": v, "resolved": actual.get(k, "UNKNOWN")}
            for k, v in expected.items() if actual.get(k) != v}


def write_config(target, settings):
    target.write_text("".join(f"CONFIG_{k}={v}\n" if v != "n" else f"# CONFIG_{k} is not set\n"
                              for k, v in settings.items()))


def ci_settings(src, branch):
    pin = PINS[branch]
    url = f"https://raw.githubusercontent.com/{pin['repository']}/{pin['commit']}/{GKI}"
    hashes = {p["url"]: p["sha256"] for p in json.loads((DEVICE / "defconfigs.json").read_text())}
    if digest(src / GKI) != hashes.get(url):
        raise ValueError(f"unexpected {branch} GKI config")
    fragment = parse_config((src / FRAGMENT).read_text()) if branch == "zepharo" else {}
    return parse_config((src / GKI).read_text()) | fragment | parse_config((DEVICE / "userspace.config").read_text()) | \
        parse_config((DEVICE / "khaje-ci.config").read_text())


def check_ci_config(target, branch):
    expected = parse_config((DEVICE / "khaje-ci.config").read_text()) | parse_config((DEVICE / "userspace.config").read_text())
    actual = parse_config(target.read_text())
    evidence = report(target.read_bytes())
    expected.update(dict.fromkeys(evidence["flags"]["ram_init"], "y"))
    expected.update(dict.fromkeys(DRIVERS.values(), "m"))
    if branch == "zepharo":
        expected.update(dict.fromkeys(ZEPHARO_DRIVERS.values(), "m"))
    differences = delta(expected, actual)
    if differences:
        raise ValueError(f"kernel build prerequisites changed: {differences}")
    return evidence


def iio_channels(text):
    values = {}
    for name, raw in re.findall(r"^[ \t]*#define[ \t]+(PSY_IIO_\w+)[ \t]+(\S+)", text, re.M):
        number = int(raw, 0)
        if name in values and values[name] != number:
            raise ValueError(f"conflicting channel {name}")
        values[name] = number
    if not values:
        raise ValueError("no PSY_IIO bindings")
    return values


def channel_report(board_text, reference, candidate):
    # A numeric ID is meaningful only for its provider. Flag changed meanings for review.
    pairs = re.findall(r"<\s*&([\w]+)\s+(PSY_IIO_\w+)\s*>", board_text)
    used = {name for _, name in pairs}
    if not used or used - reference.keys():
        raise ValueError("unmapped Xiaomi IIO channels in board source")
    missing = used - candidate.keys()
    aliases = {k: sorted(name for name, value in candidate.items() if value == reference[k] and name != k)
               for k in missing}
    providers = {node for node, name in pairs if name in missing}
    return {"references": len(pairs), "unique": len(used), "missing": sorted(missing),
            "missing_by_provider": {node: sorted({k for n, k in pairs if n == node and k in missing})
                                    for node in providers},
            "reused_ids": {k: {"id": reference[k], "candidate_names": names} for k, names in aliases.items() if names},
            "changed_ids": delta({k: reference[k] for k in used - missing}, candidate)}


def module_list(file):
    names = [Path(line.strip()).name for line in file.read_text().splitlines() if line.strip()]
    if not names or any(not name.endswith(".ko") for name in names):
        raise ValueError(f"invalid module list {file}")
    return Counter(names)


def driver_report(src, trees, modules):
    result = {}
    for path, option in (DRIVERS | ZEPHARO_DRIVERS).items():
        entry = {"option": option, "paths_present": [k for k in (*CANDIDATES, "google") if path in trees[k]]}
        for branch in CANDIDATES:
            if path not in trees[branch]:
                continue
            file = src / branch / path
            make = file.with_name("Makefile").read_text().splitlines()
            obj = COMPOSITE.get(file.stem, file.stem) + ".o"
            if file.stem in COMPOSITE and not any(file.with_suffix(".o").name in line.split() for line in make):
                raise ValueError(f"missing composite object for {path}")
            if not any(f"$(CONFIG_{option})" in line and obj in line.split() for line in make):
                raise ValueError(f"missing build rule for {path}")
            entry[branch] = {"sha256": digest(file), "compatible": re.findall(
                r'\.compatible\s*=\s*"([^"]+)"', file.read_text())}
        entry["matches_xiaomi"] = [k for k in CANDIDATES[1:] if k in entry and "xiaomi" in entry
                                   and entry[k]["sha256"] == entry["xiaomi"]["sha256"]]
        entry["listed_in"] = [k for k, names in modules.items() if obj[:-2] + ".ko" in names]
        result[path] = entry
    return result


def board(src):
    # Literal evidence only. Never evaluate Android makefiles or expand their shell commands.
    text = (src / "BoardConfig.mk").read_text() + "\n" + (src / "device.mk").read_text()
    keys = ("TARGET_BOARD_PLATFORM", "TARGET_KERNEL_VERSION", "TARGET_FORCE_PREBUILT_KERNEL",
            "KERNEL_PREBUILT_DIR", "BOARD_INIT_BOOT_HEADER_VERSION", "BOARD_BOOT_HEADER_VERSION",
            "BOARD_KERNEL_PAGESIZE", "BOARD_SUPER_PARTITION_SIZE", "TARGET_USES_ST_NFC")
    return {k: v.strip() for k, v in re.findall(r"^(\w+)\s*:=\s*([^#\n]+)", text, re.M) if k in keys}


def external_modules(root, paths):
    touch = root / "qcom/opensource/touch-drivers"
    compatible = set()
    for file in touch.rglob("*.c"):
        compatible.update(re.findall(r'\.compatible\s*=\s*"([^"]+)"', file.read_text(errors="replace")))
    return {"touch_sources": sorted(str(f.relative_to(root)) for f in touch.rglob("*.c")),
            "touch_compatible": sorted(compatible),
            "unmatched_touch": sorted({"goodix,gt9896", "focaltech,fts"} - compatible),
            "st21nfc_path": sorted(p for p in paths if "st21nfc" in p.lower() or "stm_nfc" in p.lower()),
            "kbuild": sorted(str(f.relative_to(root)) for f in root.rglob("Kbuild")),
            "module_abi": "NOT_TESTED"}


def compare(src, trees):
    modules = {"xiaomi": module_list(src / "xiaomi" / MODULES)}
    modules["zepharo"] = module_list(src / "zepharo" / MODULES)
    for name, folder in (("ramdisk", "ramdisk"), ("vendor", "vendor"), ("system", "system"), ("recovery", "ramdisk")):
        file = "modules.load.recovery" if name == "recovery" else "modules.load"
        modules[name] = module_list(src / "modules/modules" / folder / file)
    xiaomi, ramdisk = set(modules["xiaomi"]), set(modules["ramdisk"])
    versions = {}
    for name in (*CANDIDATES, "google"):
        make = (src / name / "Makefile").read_text()
        versions[name] = {"version": ".".join(re.search(rf"^{key} = (\d+)$", make, re.M)[1]
                                            for key in ("VERSION", "PATCHLEVEL", "SUBLEVEL")),
                          "gki_sha256": digest(src / name / GKI), "topaz_fragment": FRAGMENT in trees[name]}
    bindings = {k: iio_channels((src / k / "include" / IIO).read_text()) for k in CANDIDATES}
    board_dtsi = (src / "dts/qcom/topaz-khaje-idp-nopmi.dtsi").read_text()
    return {"project": "ORCA", "target": "aarch64", "source_sha256": digest_files(ROOT, INPUTS),
            "implementation": "IMPLEMENTED", "verification": "INTEGRATION_TESTED",
            "pins": PINS, "versions": versions, "boards": {k: board(src / k) for k in ("shelby", "sd685")},
            "iio": {k: channel_report(board_dtsi, bindings["xiaomi"], bindings[k]) for k in CANDIDATES[1:]},
            "tnf_iio_vs_codelinaro": {k: channel_report((src / f"tnf_dts/qcom/{k}.dtsi").read_text(),
                                                        bindings["zepharo"], bindings["codelinaro"])
                                   for k in TNF_VARIANTS},
            "external_modules": external_modules(src / "tnf_modules", trees["tnf_modules"]),
            "fragments_identical": digest(src / "xiaomi" / FRAGMENT) == digest(src / "zepharo" / FRAGMENT),
            "khaje_stock_defconfig": report((src / "zepharo/arch/arm64/configs/khaje-stock_defconfig").read_bytes()),
            "drivers": driver_report(src, trees, modules),
            "modules": {"counts": {k: {"unique": len(v), "lines": v.total(), "duplicates": sorted(v - Counter(v.keys()))}
                                    for k, v in modules.items()},
                        "zepharo_only": sorted(modules["zepharo"].keys() - xiaomi),
                        "missing_in_zepharo": sorted(xiaomi - modules["zepharo"].keys()),
                        "shared": len(xiaomi & ramdisk), "only_xiaomi": sorted(xiaomi - ramdisk),
                        "only_ramdisk": sorted(ramdisk - xiaomi)},
            "physical_device": "NOT_TESTED", "boot": "BLOCKED", "kernel_build": "NOT_TESTED"}


def sandbox(src, work, llvm, trees="dts"):
    # Run only host Kconfig and dtc tools. Sources and tools are read-only, without network or a home mount.
    cmd = ["bwrap", "--unshare-all", "--die-with-parent", "--cap-drop", "ALL", "--new-session", "--clearenv",
           "--setenv", "LC_ALL", "C", "--setenv", "PATH", "/tools/bin:/usr/bin", "--setenv", "HOME", "/tmp",
           "--setenv", "LD_LIBRARY_PATH", "/tools/lib", "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
           "--symlink", "usr/lib", "/lib64", "--symlink", "usr/bin", "/bin", "--proc", "/proc", "--dev", "/dev",
           "--tmpfs", "/tmp", "--ro-bind", llvm, "/tools", "--ro-bind", src.parent / trees, "/trees",
           "--ro-bind", src, "/src", "--bind", work, "/out", "--chdir", "/src", "--"]

    def run(*args, allow_error=False):
        proc = subprocess.run([*cmd, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
        with (work / "build.log").open("ab") as log:
            log.write(("$ " + " ".join(args) + "\n").encode() + proc.stdout)
        if proc.returncode and not allow_error:
            raise RuntimeError(proc.stdout.decode(errors="replace")[-1200:])
        return proc

    return run


def config(src, work, fragment, run, output):
    make = ["make", "-s", "-j1", "O=/out", "ARCH=arm64", "LLVM=1", "LLVM_IAS=1", "HOSTCC=gcc"]
    gki = parse_config((src / GKI).read_text())
    requested = parse_config(fragment.read_text())
    settings = gki | requested
    target = work / ".config"
    write_config(target, settings)
    run(*make, "olddefconfig")
    before = parse_config(target.read_text())
    diff = delta(requested, before)
    keys = set()
    for file in src.rglob("Kconfig*"):
        if file.is_file():
            keys.update(re.findall(r"^\s*(?:menu)?config\s+(\w+)", file.read_text(errors="replace"), re.M))
    result = {"requested_count": len(requested), "matched": len(requested) - len(diff), "differences": diff,
              "undeclared": sorted(requested.keys() - keys), "baseline": report(target.read_bytes())}
    (output / f"{src.name}.config").write_bytes(target.read_bytes())
    if src.name in CANDIDATES[1:]:
        extra = parse_config((DEVICE / "userspace.config").read_text())
        write_config(target, settings | extra)
        run(*make, "olddefconfig")
        final = parse_config(target.read_text())
        if delta(extra, final):
            raise ValueError("Userspace fragment did not survive olddefconfig")
        result["userspace_test"] = report(target.read_bytes())
        result["changed_for_userspace"] = {
            k: {"before": before.get(k, "UNKNOWN"), "after": final.get(k, "UNKNOWN")}
            for k in before.keys() | final.keys() if before.get(k) != final.get(k)}
        (output / f"{src.name}-userspace.config").write_bytes(target.read_bytes())
        write_config(target, ci_settings(src, src.name))
        run(*make, "olddefconfig")
        result["ci_probe"] = check_ci_config(target, src.name)
        (output / f"{src.name}-ci.config").write_bytes(target.read_bytes())
    run(*make, "scripts_dtc")
    return result


def overlay_ids(text):
    pairs = re.findall(r"qcom,msm-id\s*=\s*([^;]+);", text)
    return sorted({int(num, 0) for pair in pairs for num in re.findall(r"<\s*(0x[0-9A-Fa-f]+|[0-9]+)\s+", pair)})


def overlay_board_id(text):
    # The pinned TNF overlays use exactly one pair. Never discard the subtype.
    values = re.findall(r"qcom,board-id\s*=\s*([^;]+);", text)
    if len(values) == 1:
        cell = r"(0x[0-9a-fA-F]+|[0-9]+)"
        pair = re.fullmatch(rf"<\s*{cell}\s+{cell}\s*>\s*", values[0])
        if pair:
            return [int(value, 0) for value in pair.groups()]
    raise ValueError("expected one board ID and subtype in the overlay")


def device_tree(work, run, control_header=None, variant=None):
    result = {}
    dtc = "/out/scripts/dtc/dtc"
    parts = dict(TREES)
    if variant:
        parts["board"] = variant + "-khaje-idp-nopmi-overlay"
        product = variant.split("-", 1)[0]
        parts["display"] = f"display/display/{product}-sde-display-idp-nopmi-overlay"
    # Isolate header effects. Never substitute this probe for the original board result or merge it.
    if control_header:
        header = work / "control" / IIO
        header.parent.mkdir(parents=True)
        header.write_bytes(control_header.read_bytes())
        parts["xiaomi_header_control"] = TREES["board"]
    for part, file in parts.items():
        control = ["-I/out/control"] if part == "xiaomi_header_control" else []
        run("clang", "-E", "-nostdinc", "-undef", "-D__DTS__", "-x", "assembler-with-cpp", *control, "-I/src/include",
            "-I/trees/qcom", "-I/trees/qcom/display/display", f"/trees/qcom/{file}.dts", "-o", f"/out/{part}.pp")
        source = (work / f"{part}.pp").read_text()
        names = sorted(set(re.findall(r"\bPSY_IIO_[A-Z0-9_]+\b", source)))
        proc = run(dtc, "-@", "-I", "dts", "-O", "dtb", "-o", f"/out/{part}.bin", f"/out/{part}.pp", allow_error=True)
        result[part] = {"exit": proc.returncode, "unresolved_iio": names, "warnings": proc.stdout.count(b"Warning (")}
        result[part]["msm_ids"] = overlay_ids(source)
        if variant and part in ("board", "display"):
            result[part]["board_id"] = overlay_board_id(source)
        if not proc.returncode:
            result[part]["sha256"] = digest(work / f"{part}.bin")
    result["merged"] = False
    result["common_msm_ids"] = sorted(set.intersection(*(set(result[k]["msm_ids"]) for k in TREES)))
    if variant and result["board"]["board_id"] != result["display"]["board_id"]:
        return result
    if result["common_msm_ids"] and all(result[k]["exit"] == 0 for k in TREES):
        run("/out/scripts/dtc/fdtoverlay", "-i", "/out/base.bin", "-o", "/out/combined.dtb",
            "/out/board.bin", "/out/display.bin")
        run(dtc, "-I", "dtb", "-O", "dts", "-o", "/out/combined.dts", "/out/combined.dtb")
        result["merged"] = True
        result["combined_sha256"] = digest(work / "combined.dtb")
        combined = (work / "combined.dts").read_text()
        result["compatible"] = sorted(set(re.findall(
            r'compatible = "((?:st,st21nfc|goodix,gt\w+|focaltech,fts\w*|qcom,nopmi-chg|sm,sm5602|'
            r'ti,bq2589x-1|lionsemi,ln8000-master|sc,sc8551-standalone|richtek,rt1711h|qcom,cp_manager))";', combined)))
    return result


def check_tools(run):
    profile = json.loads(LOCK.read_text())["profiles"]["arch"]
    versions = {}
    for command in ("clang", "ld.lld", "gcc", "make", "flex", "bison"):
        if command in ("clang", "ld.lld"):
            binary = run("which", command).stdout.decode().strip()
            key = "clang_sha256" if command == "clang" else "lld_sha256"
            if run("sha256sum", binary).stdout.decode().split()[0] != profile[key]:
                raise ValueError(f"unexpected {command} binary")
        versions[command] = run(command, "--version").stdout.decode().splitlines()[0]
    return versions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path, help="dedicated Git object cache on a Linux filesystem")
    parser.add_argument("output", type=Path, help="new report directory")
    parser.add_argument("--fetch", action="store_true", help="populate pinned source cache from GitHub")
    parser.add_argument("--resolve", action="store_true", help="test Kconfig and device trees inside bubblewrap")
    parser.add_argument("--llvm", type=Path, default=Path("/usr"), help="prefix containing bin/ld.lld and lib/")
    args = parser.parse_args()
    if args.output.exists():
        parser.error("output directory exists")
    with tempfile.TemporaryDirectory(prefix="orca-topaz-") as tmp:
        src = Path(tmp) / "sources"
        inventories = {k: materialize(k, args.cache, src / k, args.fetch) for k in PINS}
        summary = compare(src, inventories)
        args.output.mkdir(parents=True)
        if args.resolve:
            for name in CANDIDATES:
                work = Path(tmp) / name
                work.mkdir()
                run = sandbox(src / name, work, args.llvm.resolve(strict=True))
                try:
                    versions = check_tools(run)
                    summary[name] = config(src / name, work, src / "xiaomi" / FRAGMENT, run, args.output)
                    summary[name]["host_tools"] = versions
                    control = src / "xiaomi/include" / IIO if name == "codelinaro" else None
                    summary[name]["dt"] = device_tree(work, run, control)
                    if name == "zepharo":
                        run_tnf = sandbox(src / name, work, args.llvm.resolve(strict=True), "tnf_dts")
                        summary[name]["tnf"] = {variant: device_tree(work, run_tnf, variant=variant)
                                                for variant in TNF_VARIANTS}
                finally:
                    if (work / "build.log").exists():
                        (args.output / f"{name}.log").write_bytes((work / "build.log").read_bytes())
        (args.output / "comparison.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n")
        checks = [f"{digest(f)}  {f.name}\n" for f in sorted(args.output.iterdir())]
        (args.output / "SHA256SUMS").write_text("".join(checks))
        if args.resolve and (any(item["changed_ids"] or item["missing"] for item in summary["iio"].values())
                             or any(summary[k]["differences"] or not summary[k]["dt"]["merged"] for k in CANDIDATES)
                             or any(not item["merged"] for item in summary["zepharo"]["tnf"].values())):
            print("Kconfig or overlay mismatch. See comparison.json.", file=sys.stderr)
            return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
