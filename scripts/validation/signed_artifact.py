"""Check detached signatures on ORCA lab metadata. This tool cannot install an update."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


ALGORITHM = "ML-DSA-87"
CONTEXT = "ORCA-lab-rootfs-v2"
SIGNATURE_BYTES = 4627
# RFC 9881 SubjectPublicKeyInfo, id-ml-dsa-87, absent parameters, 2592 key bytes.
PUBLIC_KEY_PREFIX = bytes.fromhex("30820a32300b060960864801650304031303820a2100")
PUBLIC_KEY_BYTES = len(PUBLIC_KEY_PREFIX) + 2592


def openssl(arguments, *, cwd=None):
    executable = os.environ.get("ORCA_OPENSSL", "openssl")
    try:
        return subprocess.run([executable, *arguments], cwd=cwd, timeout=10, capture_output=True)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ValueError("OpenSSL with ML-DSA-87 support is required") from error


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
    record = {"schema": 2, "algorithm": ALGORITHM, "project": "ORCA", "channel": "lab", "target": "virt-aarch64",
              "type": "rootfs", "sequence": sequence, "filename": "orca-aarch64.tar",
              "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    return (json.dumps(record, sort_keys=True, separators=(",", ":")) + "\n").encode()


def verify(artifact, document, signature, trusted_key, fingerprint, current):
    check(type(current) is int and current >= 0, "invalid local version")
    check(re.fullmatch(r"[0-9a-f]{64}", fingerprint), "expected public key SHA-256")
    public = regular(trusted_key, 4096)
    check(hashlib.sha256(public).hexdigest() == fingerprint, "wrong trusted key")
    body = regular(document, 4096)
    sig = regular(signature, SIGNATURE_BYTES)
    check(len(sig) == SIGNATURE_BYTES, "unexpected ML-DSA-87 signature length")
    with tempfile.TemporaryDirectory(prefix="orca-verify-") as tmp:
        folder = Path(tmp)
        for name, data in [("metadata.json", body), ("key.pem", public), ("signature", sig)]:
            (folder / name).write_bytes(data)
        algorithms = openssl(["list", "-signature-algorithms"])
        check(algorithms.returncode == 0 and
              re.search(rb"(?<![A-Za-z0-9-])ML-DSA-87(?![A-Za-z0-9-])", algorithms.stdout),
              "OpenSSL with ML-DSA-87 support is required")
        key = openssl(["pkey", "-pubin", "-in", "key.pem", "-pubout", "-outform", "DER"], cwd=folder)
        check(key.returncode == 0 and len(key.stdout) == PUBLIC_KEY_BYTES and
              key.stdout.startswith(PUBLIC_KEY_PREFIX), "trusted key must be ML-DSA-87")
        check(openssl(["pkeyutl", "-verify", "-pubin", "-inkey", "key.pem", "-rawin",
                       "-pkeyopt", "context-string:" + CONTEXT,
                       "-in", "metadata.json", "-sigfile", "signature"], cwd=folder).returncode == 0,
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
