"""Prepare source-built OpenSSL with the official ML-DSA implementation."""

import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import host_tools


def prepare(output, offline=None, jobs=2):
    host_tools.prepare(output, "openssl", offline, jobs)
    return output.absolute() / "bin/openssl"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--offline-buildroot", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    arguments = parser.parse_args()
    print(prepare(arguments.output, arguments.offline_buildroot, arguments.jobs))
