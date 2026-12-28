"""Check mutations in temporary copies with recomputed outer checksums."""

import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/validation"))
from check_build import check_shell, check_vm, rootfs, sha256


def exercise(archive, virt, shell):
    rootfs.verify(archive)
    base = json.loads((archive / "manifest.json").read_text())
    check_vm(archive, virt, base)
    check_shell(archive, shell, base)
    cases = [
        (virt, check_vm, "console.log", b"ORCA reboot", b"ORCA poweroff", "unexpected boot sequence"),
        (virt, check_vm, "initramfs.cpio.gz", b"\x1f\x8b", b"\x00\x00", "different initramfs"),
        (shell, check_shell, "installed", b"P:openrc\n", b"P:other\n", "different package inventory"),
        (shell, check_shell, "build.log", b"0 failed", b"10 failed", "incomplete Qt tests"),
        (shell, check_shell, "manifest.json", base["rootfs_sha256"].encode(), b"0" * 64, "different rootfs"),
    ]
    for original, check, name, old, new, reason in cases:
        with tempfile.TemporaryDirectory(prefix="orca-evidence-") as tmp:
            directory = shutil.copytree(original, Path(tmp) / "copy")
            path = directory / name
            data = path.read_bytes()
            if old not in data:
                raise AssertionError(f"missing mutation input in {name}")
            path.write_bytes(data.replace(old, new, 1))
            sums = directory / "SHA256SUMS"
            sums.write_text(sums.read_text().replace(sha256(data), sha256(path.read_bytes())))
            try:
                check(archive, directory, base)
            except ValueError as error:
                if reason not in str(error):
                    raise
                print(f"Rejected {name} ({reason})")
            else:
                raise AssertionError(f"accepted inconsistent {name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("virt", type=Path)
    parser.add_argument("shell", type=Path)
    args = parser.parse_args()
    exercise(args.archive, args.virt, args.shell)
