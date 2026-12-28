"""Change one field at a time in a private copy, bypassing the outer checksums."""

import argparse
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/build"))
from rootfs import INITTAB, LOCK, TAR, check_archive, verify


def tamper(original, path, name, action):
    with tarfile.open(original, "r:") as source, tarfile.open(path, "w:") as dst:
        for item in source:
            content = source.extractfile(item) if item.isfile() else None
            if item.name == name:
                if action == "omit":
                    continue
                if action == "owner":
                    item.uid = 1000
                elif action == "escape":
                    item.linkname = "../../../../tmp"
                else:
                    data = content.read()
                    if action == "elf":
                        data = data[:18] + b"\x3e\x00" + data[20:]
                    if action == "unlock":
                        data = data.replace(b"root:!:", b"root::")
                    if action == "database":
                        data = data.replace(b"P:openrc\n", b"P:almost\n")
                    item.size = len(data)
                    content = io.BytesIO(data)
            dst.addfile(item, content)


def test(directory):
    verify(directory)
    with tempfile.TemporaryDirectory() as tmp:
        bad = Path(tmp) / "tampered.tar"
        for name, action in [("sbin/openrc", "omit"), ("etc/shadow", "unlock"), ("bin/sh", "escape"),
                             ("bin/busybox", "elf"), ("etc/inittab", "owner"),
                             ("etc/runlevels/boot/hostname", "omit"), ("lib/apk/db/installed", "database")]:
            tamper(directory / TAR, bad, name, action)
            try:
                check_archive(bad, json.loads(LOCK.read_text()), INITTAB.read_bytes())
            except ValueError as error:
                print(f"Rejected {name} ({action}): {error}")
            else:
                raise AssertionError(f"accepted {name} ({action})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    test(parser.parse_args().directory)
