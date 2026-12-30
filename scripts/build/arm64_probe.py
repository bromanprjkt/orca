"""Cross-compile and verify a small ARM64 musl executable without running it."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from alpine_sysroot import fetch, prepare_sysroot, require, sha256

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "build/toolchain/arm64-musl.json"
SOURCE = ROOT / "tests/arm64/probe.c"
INPUTS = [LOCK, SOURCE, Path(__file__).resolve(), Path(__file__).with_name("alpine_sysroot.py").resolve()]
BINARY = "orca-arm64-musl"
ARTIFACT = (BINARY, "manifest.json", "build.log", "toolchain.json")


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


def compile_probe(directory, target, sysroot, clang, linker, *, source=SOURCE,
                  binary=BINARY, extra_cflags=()):
    directory.mkdir()
    obj = directory / "probe.o"
    elf = directory / binary
    lib = sysroot / "usr/lib"
    env = {k: os.environ[k] for k in ("PATH", "LD_LIBRARY_PATH") if k in os.environ}
    env.update(LC_ALL="C", SOURCE_DATE_EPOCH="0", TMPDIR=str(directory))
    commands = [
        [clang, "--no-default-config", f"--target={target}", f"--sysroot={sysroot}",
         "-nostdinc", "-isystem", sysroot / "usr/include", "-std=c11", "-Wall", "-Wextra",
         "-Werror", "-Os", "-fPIE", "-fno-ident", *extra_cflags, "-c", source, "-o", obj],
        [linker, "-m", "aarch64elf", f"--sysroot={sysroot}", "-pie", "-z", "relro",
         "-z", "now", "--dynamic-linker=/lib/ld-musl-aarch64.so.1", "-o", elf,
         lib / "Scrt1.o", lib / "crti.o", obj, lib / "libc.so", lib / "crtn.o"],
    ]
    for cmd in commands:
        subprocess.run(cmd, check=True, cwd=directory, env=env)
    return elf


def check_headers(report):
    for pattern in (r"Class:\s+ELF64\b", r"Data:.*little endian", r"Machine:\s+AArch64\b",
                    r"Type:\s+DYN\b", r"Entry point address:\s+0x[1-9a-fA-F]"):
        require(re.search(pattern, report), f"bad ELF header, expected {pattern}")
    interpreters = re.findall(r"Requesting program interpreter: ([^\]]+)", report)
    needed = re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", report)
    require(interpreters == ["/lib/ld-musl-aarch64.so.1"], "unexpected ELF interpreter")
    require(needed == ["libc.musl-aarch64.so.1"], "unexpected ELF dependencies")
    require(not re.search(r"\((RPATH|RUNPATH)\)", report), "unexpected ELF search path")


def inspect(elf):
    report = output("readelf", "-W", "-h", "-l", "-d", elf)
    check_headers(report)
    return report


def checksums(folder):
    return "".join(f"{sha256((folder / name).read_bytes())}  {name}\n" for name in ARTIFACT)


def verify(folder):
    require({p.name for p in folder.iterdir()} == {*ARTIFACT, "SHA256SUMS"}, "wrong file set")
    require(all(p.is_file() and not p.is_symlink() for p in folder.iterdir()), "unsafe artifact")
    require(sum(p.stat().st_size for p in folder.iterdir()) <= 10_000_000, "artifact exceeds 10 MB")
    require(checksums(folder) == (folder / "SHA256SUMS").read_text(), "checksum mismatch")
    require((folder / "toolchain.json").read_bytes() == LOCK.read_bytes(), "toolchain lock mismatch")
    lock = json.loads(LOCK.read_text())
    manifest = json.loads((folder / "manifest.json").read_text())
    profile = lock["profiles"][manifest["profile"]]
    for tool in ("clang", "lld"):
        require(manifest["tools"][tool]["sha256"] == profile[f"{tool}_sha256"], "tool mismatch")
    require(manifest["sysroot_sha256"] == lock["alpine"]["sysroot_sha256"], "sysroot mismatch")
    require(manifest["project"] == "ORCA" and manifest["verification"] == "COMPILED"
            and manifest["runtime"] == "NOT_TESTED", "invalid build status")
    require(manifest["source_sha256"] == digest_files(ROOT, INPUTS), "source mismatch")
    require(manifest["target"] == "aarch64-linux-musl", "unexpected target")
    require(manifest["elf_sha256"] == sha256((folder / BINARY).read_bytes()), "manifest mismatch")
    if os.environ.get("GITHUB_ACTIONS") == "true":
        require(manifest["revision"] == os.environ["GITHUB_SHA"], "wrong CI revision")
        require(manifest["build_id"] == os.environ["GITHUB_RUN_ID"], "wrong CI run")
        require(manifest["attempt"] == os.environ["GITHUB_RUN_ATTEMPT"], "wrong CI attempt")
        require(manifest["profile"] == "ubuntu-24.04", "wrong CI toolchain")
    inspect(folder / BINARY)


def build(destination, profile):
    lock = json.loads(LOCK.read_text())
    source_hash = digest_files(ROOT, INPUTS)
    revision = output("git", "-C", ROOT, "rev-parse", "HEAD") if (ROOT / ".git").exists() else None
    require(not destination.exists(), f"output already exists: {destination}")
    with tempfile.TemporaryDirectory(prefix="orca-arm64-") as tmp:
        work = Path(tmp)
        clang, linker, versions = tools(lock["profiles"][profile], work)
        sysroot = prepare_sysroot(work, lock["alpine"])
        sysroot_hash = digest_files(sysroot, sysroot.rglob("*"))
        require(sysroot_hash == lock["alpine"]["sysroot_sha256"], "sysroot mismatch")
        builds = [compile_probe(work / d, lock["target"], sysroot, clang, linker)
                  for d in ("first", "second")]
        report = inspect(builds[0])
        hashes = [sha256(elf.read_bytes()) for elf in builds]
        require(hashes[0] == hashes[1], f"non-reproducible builds: {hashes}")
        stage = work / "artifact"
        stage.mkdir()
        shutil.copyfile(builds[0], stage / BINARY)
        shutil.copyfile(LOCK, stage / "toolchain.json")
        manifest = {
            "project": "ORCA", "target": lock["target"], "profile": profile,
            "build_id": os.environ.get("GITHUB_RUN_ID", f"local-{source_hash[:12]}"),
            "attempt": os.environ.get("GITHUB_RUN_ATTEMPT", "1"),
            "revision": revision, "source_sha256": source_hash, "tools": versions,
            "sysroot_sha256": sysroot_hash,
            "elf_sha256": hashes[0], "verification": "COMPILED", "runtime": "NOT_TESTED",
        }
        (stage / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        (stage / "build.log").write_text(
            f"{profile}: {lock['target']}\nTwo clean builds: {hashes}\n"
            f"{output('readelf', '--version').splitlines()[0]}\n{report}\n"
        )
        (stage / "SHA256SUMS").write_text(checksums(stage))
        verify(stage)
        shutil.copytree(stage, destination)
        print(f"Two identical builds, ELF SHA-256 {hashes[0]}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=("build", "verify"))
    parser.add_argument("directory", type=Path)
    parser.add_argument("--profile", choices=("arch", "ubuntu-24.04"), default="ubuntu-24.04")
    args = parser.parse_args()
    if args.operation == "build":
        build(args.directory, args.profile)
    verify(args.directory)
    print("Manifest, checksums and ARM64 musl ELF verified. Runtime not tested.")
