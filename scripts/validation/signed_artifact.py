"""Check detached signatures on ORCA lab metadata. This tool cannot install an update."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def check(condition, reason):
    if not condition:
        raise ValueError(reason)


def regular(path, maximum):
    check(path.is_file() and not path.is_symlink() and 0 < path.stat().st_size <= maximum,
          f"unsafe input: {path.name}")
    return path.read_bytes()


def metadata(artifact, sequence):
    check(type(sequence) is int and sequence > 0, "expected a positive sequence")
    data = regular(artifact, 20_000_000)
    record = {"schema": 1, "project": "ORCA", "channel": "lab", "target": "virt-aarch64",
              "type": "rootfs", "sequence": sequence, "filename": "orca-aarch64.tar",
              "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    return (json.dumps(record, sort_keys=True, separators=(",", ":")) + "\n").encode()


def verify(artifact, document, signature, trusted_key, fingerprint, current):
    check(type(current) is int and current >= 0, "invalid local version")
    check(re.fullmatch(r"[0-9a-f]{64}", fingerprint), "expected public key SHA-256")
    public = regular(trusted_key, 4096)
    check(hashlib.sha256(public).hexdigest() == fingerprint, "wrong trusted key")
    body = regular(document, 4096)
    sig = regular(signature, 64)
    check(len(sig) == 64, "unexpected signature length")
    with tempfile.TemporaryDirectory(prefix="orca-verify-") as tmp:
        folder = Path(tmp)
        for name, data in [("metadata.json", body), ("key.pem", public), ("signature", sig)]:
            (folder / name).write_bytes(data)
        check(subprocess.run(["openssl", "pkeyutl", "-verify", "-pubin", "-inkey", "key.pem",
                              "-rawin", "-in", "metadata.json", "-sigfile", "signature"],
                             cwd=folder, timeout=10, capture_output=True).returncode == 0,
              "metadata signature rejected")
    record = json.loads(body)
    check(isinstance(record, dict), "unexpected metadata")
    sequence = record.get("sequence")
    check(type(sequence) is int and sequence > current, "rollback or replay rejected")
    check(artifact.name == "orca-aarch64.tar" and metadata(artifact, sequence) == body,
          "wrong artifact, target or schema")
    return record


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("artifact", type=Path)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("signature", type=Path)
    parser.add_argument("--trusted-key", type=Path, required=True)
    parser.add_argument("--fingerprint", required=True)
    parser.add_argument("--current", required=True, type=int)
    args = parser.parse_args()
    result = verify(args.artifact, args.metadata, args.signature, args.trusted_key,
                    args.fingerprint, args.current)
    print("Verified lab artifact", result["sha256"], "for", result["target"])
