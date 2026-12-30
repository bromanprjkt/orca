"""Inspect an existing local Kbuild O= directory. Never emit a kernel Image or CI build ID."""

import argparse
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
from alpine_sysroot import require
from arm64_probe import digest_files, tools
import kernel

SOURCES = [Path(__file__).resolve(), *kernel.SOURCES]


def inspect(build, profile, output):
    require(not output.exists(), "use a new output directory")
    config = build / ".config"
    flags = kernel.check_config(config, profile)
    release = (build / "include/config/kernel.release").read_text().strip()
    require(release == kernel.SPEC["linux"]["version"] + "-orca", "unexpected Kbuild release")
    with tempfile.TemporaryDirectory() as work:
        tc = json.loads(kernel.LOCK.read_text())["profiles"]["arch"]
        _, _, versions = tools(tc, Path(work))
    require(f'CONFIG_CC_VERSION_TEXT="{versions["clang"]["version"]}"' in config.read_text().splitlines(),
            "unexpected Kconfig compiler")
    objects = {}
    for path, option in kernel.object_targets(profile).items():
        obj = build / path
        command = obj.with_name(f".{obj.name}.cmd")
        text = command.read_text()
        require(f"savedcmd_{path} := clang " in text and "--target=aarch64-linux-gnu" in text and
                f"source_{path} := " in text, f"unexpected Kbuild command for {path}")
        objects[path] = {"sha256": kernel.check_object(obj, os.environ), "cmd_sha256": kernel.digest(command),
                         "builtin": option}
    board = None
    if profile in kernel.BOARDS:
        board = kernel.digest(build / f"{profile}-probe.dtb")
        require(board == kernel.BOARDS[profile]["dtb_sha256"], "unexpected board probe")
    source = digest_files(ROOT, SOURCES)
    info = dict(project="ORCA", profile=profile, target="aarch64", kernel=kernel.SPEC["linux"],
                build_id=f"local-objects-{profile}-{source[:12]}-{flags['sha256'][:12]}",
                revision=None, source_sha256=source, config=flags, release=release, tools=versions,
                objects=objects, dtb_sha256=board, implementation="IN_PROGRESS", verification="COMPILED",
                image=None, boot="NOT_TESTED", device="NOT_TESTED",
                limitations=["Local incremental object inspection only. No clean CI build or link."])
    output.mkdir(parents=True)
    shutil.copyfile(config, output / "kernel.config")
    # Keep paths to local compilers, private directories and environments out of reports.
    (output / "build.log").write_text("".join(f"Inspected {path}  {item['sha256']}\n"
                                            for path, item in objects.items()))
    (output / "manifest.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n")
    (output / "SHA256SUMS").write_text(kernel.checksums(output))
    print(info["build_id"], release, len(objects), "objects")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--target", required=True, choices=kernel.PROFILES)
    args = parser.parse_args()
    inspect(args.build, args.target, args.output)
