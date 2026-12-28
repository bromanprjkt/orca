"""Run headless QEMU with a private, pinned x86_64 musl loader on Linux."""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import urllib.request

from alpine_sysroot import require

LOCK = Path(__file__).resolve().with_name("qemu-linux.json")
BASE = "https://dl-cdn.alpinelinux.org/alpine/v3.25"


def prepare(work, cache):
    specs = json.loads(LOCK.read_text())
    folder = work / "qemu"
    folder.mkdir()

    def obtain(name):
        item = specs[name]
        filename = f"{name}-{item['version']}.apk"
        require(Path(filename).name == filename and item["repo"] in ("main", "community"), "invalid QEMU pin")
        path = (cache or work) / filename
        if not cache:
            url = f"{BASE}/{item['repo']}/x86_64/{filename}"
            with urllib.request.urlopen(url, timeout=120) as response, path.open("xb") as file:
                require(response.url.startswith("https://"), "unsafe package redirect")
                shutil.copyfileobj(response, file)
        with path.open("rb") as file:
            require(hashlib.file_digest(file, "sha256").hexdigest() == item["sha256"], f"wrong package {name}")
        return path

    # Skip APK scripts, firmware and files outside the loader's library path.
    with ThreadPoolExecutor(max_workers=3) as pool:
        packages = list(pool.map(obtain, specs))
    for path in packages:
        with tarfile.open(path, "r:gz", ignore_zeros=True) as package:
            for entry in package:
                if entry.name not in ("usr/bin/qemu-system-aarch64", "usr/lib/qemu/hw-display-virtio-gpu.so") and not \
                        re.fullmatch(r"(?:usr/)?lib/[^/]+\.so(?:\.[\w.-]+)?", entry.name):
                    continue
                dest = folder / Path(entry.name).name
                if entry.issym():
                    require(re.fullmatch(r"[^/]+\.so(?:\.[\w.-]+)?", entry.linkname), "unsafe library link")
                    dest.symlink_to(entry.linkname)
                else:
                    require(entry.isfile(), "bad QEMU package entry")
                    with dest.open("xb") as out:
                        shutil.copyfileobj(package.extractfile(entry), out)
    ld = folder / "ld-musl-x86_64.so.1"
    ld.chmod(0o700)
    command = ["/usr/bin/env", "-i", "LC_ALL=C", f"QEMU_MODULE_DIR={folder}", str(ld), "--library-path",
               str(folder), str(folder / "qemu-system-aarch64")]
    version = subprocess.check_output([*command, "--version"], timeout=20, text=True).splitlines()[0]
    expected = specs["qemu-system-aarch64"]["version"].split("-r")[0]
    require(version.split()[:4] == ["QEMU", "emulator", "version", expected], "unexpected QEMU version")
    return command, version
