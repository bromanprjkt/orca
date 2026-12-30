"""Build ORCA's USB diagnostic service with the pinned ARM64 musl toolchain."""

import json
from pathlib import Path

import arm64_probe as arm64
from alpine_sysroot import prepare_sysroot, require

SOURCE = arm64.ROOT / "system/debug/usb-debug.c"
BINARY = "orca-usb-debug"
SOURCES = (SOURCE, Path(__file__).resolve(), *arm64.INPUTS)


def build(work, *, profile="ubuntu-24.04"):
    work.mkdir()
    lock = json.loads(arm64.LOCK.read_text())
    clang, linker, tools = arm64.tools(lock["profiles"][profile], work)
    sysroot = prepare_sysroot(work, lock["alpine"])
    require(arm64.digest_files(sysroot, sysroot.rglob("*")) == lock["alpine"]["sysroot_sha256"],
            "different USB debug sysroot")
    builds = [arm64.compile_probe(work / name, lock["target"], sysroot, clang, linker,
                                 source=SOURCE, binary=BINARY,
                                 extra_cflags=("-D_FORTIFY_SOURCE=2", "-fstack-protector-strong"))
              for name in ("first", "second")]
    digest = arm64.sha256(builds[0].read_bytes())
    require(digest == arm64.sha256(builds[1].read_bytes()), "USB debug binary is not reproducible")
    report = arm64.inspect(builds[0])
    require(builds[0].stat().st_size < 256 * 1024, "USB debug binary exceeds budget")
    (work / "build.log").write_text(json.dumps(tools, sort_keys=True) + "\n" + report + "\n")
    print("ORCA USB debug ARM64 musl", digest, "two identical builds", flush=True)
    return builds[0]
