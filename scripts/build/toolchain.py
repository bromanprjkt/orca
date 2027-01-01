"""Verify pinned host compilers for freestanding ARM64 kernel builds."""

import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from source_tools import fetch, require, sha256

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "build/toolchain/arm64.json"

def output(*args):
    return subprocess.check_output(args, text=True, env={**os.environ, "LC_ALL": "C"}).strip()

def digest_files(base, files):
    lines = []
    for path in sorted(files):
        if path.is_file():
            lines.append(f"{sha256(path.read_bytes())}  {path.relative_to(base)}\n")
    return sha256("".join(lines).encode())

def tools(profile, work):
    clang = shutil.which(profile["clang"])
    if "lld_deb" in profile:
        package = work / "lld.deb"
        package.write_bytes(fetch(profile["lld_deb"]))
        subprocess.run(["dpkg-deb", "-x", package, work / "lld"], check=True)
        linker = work / "lld/usr/bin/ld.lld-18"
    else:
        linker = shutil.which("ld.lld")
    require(clang and linker, "need clang and ld.lld for the requested profile")
    versions = {}
    for name, command, marker in [("clang", clang, "clang version"), ("lld", linker, "LLD")]:
        digest = sha256(Path(command).read_bytes())
        require(digest == profile[f"{name}_sha256"], f"unrecognized {name} binary")
        line = output(command, "--version").splitlines()[0]
        require(re.search(rf"\b{marker} {re.escape(profile['version'])}(?:\s|$)", line),
                f"unexpected {name} version: {line}")
        versions[name] = {"version": line, "sha256": digest}
    return clang, linker, versions
