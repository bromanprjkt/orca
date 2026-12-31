"""Install pinned SQE firmware and links to the device-local ZAP shader."""

import json
import os
from pathlib import Path
import shutil
import subprocess

from alpine_sysroot import fetch, require, sha256
from arm64_probe import ROOT
import firmware_tools

LOCK = ROOT / "build/firmware/topaz.json"
SERVICE = ROOT / "system/userdebug/device-firmware.sh"
SPEC = json.loads(LOCK.read_text())
NOTICES = [ROOT / "LICENSES" / name for name in SPEC["notices"]]
SOURCES = [Path(__file__).resolve(), LOCK, SERVICE, *NOTICES, *firmware_tools.SOURCES]
ZAP_NAMES = ("a610_zap.mdt", *(f"a610_zap.b{i:02d}" for i in range(32)))


def install(tree):
    cache = os.environ.get("ORCA_FIRMWARE_INPUTS")
    for name, item in SPEC["firmware"].items():
        url = SPEC["repository"] + "/-/raw/" + SPEC["revision"] + "/" + item["path"]
        data = (Path(cache) / Path(name).name).read_bytes() if cache else fetch(dict(item, url=url))
        require(len(data) == item["bytes"] and sha256(data) == item["sha256"], "unexpected SQE firmware")
        dest = tree / "lib/firmware" / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        with dest.open("xb") as out:
            out.write(data)
        dest.chmod(0o644)
    notices = tree / "usr/share/licenses/orca-firmware"
    notices.mkdir(parents=True)
    for src in NOTICES:
        require(sha256(src.read_bytes()) == SPEC["notices"][src.name]["sha256"], "firmware notice changed")
        shutil.copyfile(src, notices / src.name)
        (notices / src.name).chmod(0o644)
    dest = tree / "lib/firmware/qcom/xiaomi/topaz"
    dest.mkdir(parents=True)
    for name in ZAP_NAMES:
        (dest / name).symlink_to("/run/orca/device-firmware/image/" + name)
    dest = tree / "sbin/orca-device-firmware"
    shutil.copyfile(SERVICE, dest)
    dest.chmod(0o700)
    firmware_tools.install(tree)


def check_ext4(image):
    def read(command):
        result = subprocess.run(["debugfs", "-R", command, image],
                                capture_output=True, timeout=20, check=True)
        require(result.stderr.startswith(b"debugfs ") and len(result.stderr.splitlines()) == 1,
                "missing firmware file in ext4")
        return result.stdout

    for name, item in SPEC["firmware"].items():
        data = read("cat /lib/firmware/" + name)
        require(len(data) == item["bytes"] and sha256(data) == item["sha256"],
                "wrong firmware in ext4")
    for source in NOTICES:
        data = read("cat /usr/share/licenses/orca-firmware/" + source.name)
        require(sha256(data) == SPEC["notices"][source.name]["sha256"], "wrong firmware notice in ext4")
    for name in ZAP_NAMES:
        stat = read("stat /lib/firmware/qcom/xiaomi/topaz/" + name).decode("ascii")
        target = '/run/orca/device-firmware/image/' + name
        require("Type: symlink" in stat and f'Fast link dest: "{target}"' in stat,
                "wrong device-local ZAP link in ext4")
    firmware_tools.verify_files(lambda path: read("cat " + path))
