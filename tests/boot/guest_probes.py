"""Build the guest-only Binder, network and memory checks against the pinned headers."""

import io
import json
import os
from pathlib import Path
import subprocess
import tarfile

from alpine_sysroot import fetch, prepare_sysroot, require, verified_payload
from arm64_probe import LOCK, ROOT, digest_files, inspect, tools

SOURCES = [ROOT / "tests/arm64" / (name + ".c") for name in ("binder", "memory", "network")]
HEADERS = ROOT / "build/qt/alpine.json"


def build(work):
    lock = json.loads(LOCK.read_text())
    spec = lock["alpine"]
    profile = "ubuntu-24.04" if os.environ.get("GITHUB_ACTIONS") == "true" else "arch"
    clang, linker, versions = tools(lock["profiles"][profile], work)
    root = prepare_sysroot(work, spec)
    require(digest_files(root, root.rglob("*")) == spec["sysroot_sha256"], "musl sysroot mismatch")
    pin = json.loads(HEADERS.read_text())["packages"]["linux-headers"]
    url = spec["packages"]["musl"]["url"].rsplit("/", 1)[0] + "/linux-headers-" + pin["version"] + ".apk"
    key = work / Path(spec["key"]["url"]).name
    data = verified_payload(fetch(dict(pin, url=url)), "linux-headers", pin, key)
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tar:
        for entry in tar:
            if entry.isfile() and entry.name.startswith(("usr/include/asm/", "usr/include/asm-generic/", "usr/include/linux/")):
                tar.extract(entry, root, filter="data")
    programs = {}
    for source in SOURCES:
        obj, program = work / (source.stem + ".o"), work / (source.stem + "-check")
        lib = root / "usr/lib"
        subprocess.run([clang, "--no-default-config", "--target=" + lock["target"], f"--sysroot={root}", "-nostdinc",
                        "-isystem", root / "usr/include", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Os", "-fPIE",
                        "-c", source, "-o", obj], check=True)
        subprocess.run([linker, "-m", "aarch64elf", "-pie", "-z", "relro", "-z", "now", "--dynamic-linker=/lib/ld-musl-aarch64.so.1",
                        "-o", program, lib / "Scrt1.o", lib / "crti.o", obj, lib / "libc.so", lib / "crtn.o"], check=True)
        inspect(program)
        programs[program.name] = (0o700, program.read_bytes())
    return programs, versions
