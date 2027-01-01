"""Use a verified, source-built private QEMU installation on a Linux host."""

import os
from pathlib import Path

import host_tools

LOCK = host_tools.LOCK


def prepare(work, cache=None):
    bundle = cache or os.environ.get("ORCA_HOST_TOOLS")
    if not bundle:
        raise ValueError("prepare source-built host tools and set ORCA_HOST_TOOLS")
    bundle = Path(bundle).resolve()
    report = host_tools.verify(bundle, "qemu")
    return host_tools.command(bundle, "qemu"), report["versions"]["qemu"]


def evidence(command, version):
    binary = Path(command[-1])
    bundle = binary.parents[4]
    report = host_tools.verify(bundle, "qemu")
    host_tools.require(version == report["versions"]["qemu"], "different QEMU host version")
    return {"origin": "ORCA source-built private host tools", "version": version,
            "binary_sha256": host_tools.digest(binary), "recipe": report["recipe"],
            "host_source_sha256": report["source_sha256"],
            "host_manifest_sha256": host_tools.digest(bundle / "manifest.json")}


def check_evidence(record):
    spec = host_tools.specification()
    host_tools.require(record["origin"] == "ORCA source-built private host tools"
                       and record["recipe"] == spec
                       and record["host_source_sha256"] == host_tools.source_digest()
                       and record["version"].split()[:4] ==
                       ["QEMU", "emulator", "version", spec["qemu"]["version"]],
                       "different QEMU host evidence")
    import re
    host_tools.require(all(re.fullmatch(r"[0-9a-f]{64}", record[name]) and record[name] != "0" * 64
                           for name in ("binary_sha256", "host_manifest_sha256")),
                       "invalid QEMU host digest")
