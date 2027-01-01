"""Build modem preflight and install links to device-local read-only firmware."""

import json
from pathlib import Path
import re
import tempfile

from alpine_sysroot import prepare_sysroot, require, sha256
import arm64_probe as arm64

ROOT = arm64.ROOT
SERVICE = ROOT / "system/userdebug/radio-firmware.sh"
CHECKER = ROOT / "system/userdebug/radio-firmware-check.c"
PARSER = ROOT / "device/xiaomi/redmi-note-12-4g/kernel/include/linux/soc/qcom/mdt-elf64.h"
INCLUDE = PARSER.parents[3]
SOURCES = (Path(__file__).resolve(), SERVICE, CHECKER, PARSER, *arm64.INPUTS)
SERVICE_PATH = "sbin/orca-radio-firmware"
CHECKER_PATH = "sbin/orca-radio-mdt-validate"
RECORD = "usr/share/orca/radio-runtime.json"
FIRMWARE_PREFIX = "lib/firmware/qcom/xiaomi/topaz"
FIRMWARE_NAMES = ("modem.mdt", *(f"modem.b{i:02d}" for i in range(100)))
RUNTIME_PREFIX = "/run/orca/radio-firmware/image/"


def build(work, *, profile="ubuntu-24.04"):
    work.mkdir()
    lock = json.loads(arm64.LOCK.read_text())
    clang, linker, tools = arm64.tools(lock["profiles"][profile], work)
    sysroot = prepare_sysroot(work, lock["alpine"])
    require(arm64.digest_files(sysroot, sysroot.rglob("*")) == lock["alpine"]["sysroot_sha256"],
            "different radio checker sysroot")
    binaries = [arm64.compile_probe(work / name, lock["target"], sysroot, clang, linker,
                                   source=CHECKER, binary=Path(CHECKER_PATH).name,
                                   extra_cflags=("-I", INCLUDE, "-D_FORTIFY_SOURCE=2",
                                                 "-fstack-protector-strong"))
                for name in ("first", "second")]
    digest = sha256(binaries[0].read_bytes())
    require(digest == sha256(binaries[1].read_bytes()), "radio checker is not reproducible")
    require(binaries[0].stat().st_size < 256 * 1024, "radio checker exceeds budget")
    report = arm64.inspect(binaries[0])
    (work / "build.log").write_text(json.dumps(tools, sort_keys=True) + "\n" + report + "\n")
    return binaries[0]


def install(work, tree, *, profile="ubuntu-24.04"):
    binary = build(work, profile=profile)
    paths = [SERVICE_PATH, CHECKER_PATH, RECORD,
             *(FIRMWARE_PREFIX + "/" + name for name in FIRMWARE_NAMES)]
    require(all(not (tree / name).exists() and not (tree / name).is_symlink() for name in paths),
            "radio runtime destination already exists")
    files = {}
    for name, source in ((SERVICE_PATH, SERVICE), (CHECKER_PATH, binary)):
        destination = tree / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        data = source.read_bytes()
        with destination.open("xb") as output:
            output.write(data)
        destination.chmod(0o700)
        files[name] = dict(sha256=sha256(data), bytes=len(data), mode="0o700")
    folder = tree / FIRMWARE_PREFIX
    folder.mkdir(parents=True, exist_ok=True)
    for name in FIRMWARE_NAMES:
        (folder / name).symlink_to(RUNTIME_PREFIX + name)
    record = dict(format=1, target="aarch64-linux-musl", verification="COMPILED", device="NOT_TESTED",
                  default_action="discover", modem_auto_boot=False,
                  source_sha256=arm64.digest_files(ROOT, SOURCES), files=files)
    destination = tree / RECORD
    destination.parent.mkdir(parents=True, exist_ok=True)
    with destination.open("x") as output:
        output.write(json.dumps(record, indent=2, sort_keys=True) + "\n")
    destination.chmod(0o644)
    return record


def verify_metadata(status, mode, kind="regular"):
    require(re.search(r"Type:\s+" + kind + r"\s+Mode:\s+0*" + format(mode, "o") + r"\b", status)
            and re.search(r"User:\s+0\s+Group:\s+0\b", status), "wrong radio image metadata")


def verify_ext4(image, tool):
    record = json.loads(tool("debugfs", "-R", "cat /" + RECORD, image))
    require(record.keys() == {"format", "target", "verification", "device", "default_action",
                              "modem_auto_boot", "source_sha256", "files"}
            and record["format"] == 1 and record["target"] == "aarch64-linux-musl"
            and record["verification"] == "COMPILED" and record["device"] == "NOT_TESTED"
            and record["default_action"] == "discover" and record["modem_auto_boot"] is False
            and record["source_sha256"] == arm64.digest_files(ROOT, SOURCES)
            and set(record["files"]) == {SERVICE_PATH, CHECKER_PATH}, "different radio runtime record")
    verify_metadata(tool("debugfs", "-R", "stat /" + RECORD, image), 0o644)
    with tempfile.TemporaryDirectory(prefix="orca-radio-ext4-") as temporary:
        for name, meta in record["files"].items():
            require(meta.keys() == {"sha256", "bytes", "mode"} and meta["mode"] == "0o700"
                    and re.fullmatch(r"[0-9a-f]{64}", meta["sha256"])
                    and isinstance(meta["bytes"], int) and 0 < meta["bytes"] < 256 * 1024,
                    "invalid radio executable record")
            verify_metadata(tool("debugfs", "-R", "stat /" + name, image), 0o700)
            target = Path(temporary) / "executable"
            tool("debugfs", "-R", f"dump /{name} {target}", image)
            require(target.is_file() and not target.is_symlink() and target.stat().st_size == meta["bytes"]
                    and sha256(target.read_bytes()) == meta["sha256"], "wrong radio executable in image")
            if name == CHECKER_PATH:
                arm64.inspect(target)
            else:
                require(target.read_bytes() == SERVICE.read_bytes(), "wrong radio service in image")
            target.unlink()
    for name in FIRMWARE_NAMES:
        status = tool("debugfs", "-R", f"stat /{FIRMWARE_PREFIX}/{name}", image)
        require("Type: symlink" in status and f'Fast link dest: "{RUNTIME_PREFIX}{name}"' in status
                and re.search(r"User:\s+0\s+Group:\s+0\b", status), "wrong local modem firmware link")
    return record
