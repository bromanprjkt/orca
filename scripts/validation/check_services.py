"""Validate the archived ARM64 service run against its sources, rootfs, kernel and serial log."""

import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tests/boot"), str(ROOT / "scripts/build")]
from alpine_sysroot import require
import alpine_kernels
from check_build import manifest
import kernel
import rootfs
import virt_boot
import virt_services


def verify(base, directory, artifact=None):
    rootfs.verify(base)
    root = json.loads((base / "manifest.json").read_text())
    sources = sorted(set(virt_services.SOURCES + (kernel.SOURCES if artifact else [])))
    names = {"manifest.json", "console.log"}
    require({p.name for p in directory.iterdir()} == names | {"SHA256SUMS"}, "wrong service files")
    report = manifest(directory, names, root, sources)
    if artifact:
        info = kernel.verify(artifact, "virt", True)
        origin, release = info["build_id"], info["release"]
        revision, image = info["revision"], info["image"]["sha256"]
        require(report["modules"] == [], "unexpected modules with ORCA Image")
    else:
        pin = json.loads(alpine_kernels.LTS.read_text())
        origin, release = "alpine-lts-control", "7.3.11-0-lts"
        revision, image = pin["aports_commit"], pin["image_sha256"]
        modules = report["modules"]
        require(len(modules) == len(set(modules)) and all(re.fullmatch(r"kernel/[a-zA-Z0-9_/-]+\.ko\.gz", m)
                                                         for m in modules), "bad control modules")
        for name in virt_services.MODULES:
            require(sum(Path(p).name == name + ".ko.gz" for p in modules) == 1, "incomplete control modules")
    require(report["build_id"] == f"{origin}-services-{report['source_sha256'][:12]}" and
            report["revision"] == revision and report["kernel"] == origin and report["release"] == release and
            report["image_sha256"] == image, "another kernel or build")
    require(report["target"] == "aarch64" and report["machine"] == "virt" and report["args"] == virt_services.ARGS
            and report["actions"] == [k for k, _ in virt_boot.ACTIONS], "wrong virtual machine")
    require(report["verification"] == "EMULATOR_TESTED" and report["implementation"] == "IMPLEMENTED" and
            report["gpu"] == report["android_runtime"] == "NOT_TESTED", "unexpected service test status")
    pins = json.loads(kernel.LOCK.read_text())["profiles"]
    require(any(all(report["tools"][k]["sha256"] == tc[k + "_sha256"] for k in ("clang", "lld"))
                for tc in pins.values()), "guest tools mismatch")
    qemu = json.loads(virt_services.qemu_host.LOCK.read_text())["qemu-system-aarch64"]["version"].split("-r")[0]
    require(report["qemu"].split()[:4] == ["QEMU", "emulator", "version", qemu], "wrong QEMU")
    samples = virt_services.check((directory / "console.log").read_text(), release)
    require(samples == report["swap_samples_bytes"], "swap samples do not match console")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rootfs", type=Path)
    parser.add_argument("report", type=Path)
    parser.add_argument("--kernel", type=Path, help="ORCA virt artifact. Omit for Alpine LTS control.")
    args = parser.parse_args()
    print(verify(args.rootfs, args.report, args.kernel)["build_id"], "verified both boots")
