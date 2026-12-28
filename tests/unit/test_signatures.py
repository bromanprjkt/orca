import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/validation"))
from signed_artifact import metadata, verify


def exercise(folder, artifact):
    # Keep the test private key in memory. No release credentials are used.
    private = subprocess.check_output(["openssl", "genpkey", "-algorithm", "ED25519"])
    key = folder / "test.pub"
    key.write_bytes(subprocess.check_output(["openssl", "pkey", "-pubout"], input=private))
    pin = hashlib.sha256(key.read_bytes()).hexdigest()
    note = folder / "metadata.json"
    signature = folder / "signature"
    note.write_bytes(metadata(artifact, 2))

    def sign():
        signature.write_bytes(subprocess.check_output(
            ["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", "/dev/stdin", "-in", note], input=private))

    def rejected(reason, target=artifact, fingerprint=pin, current=1):
        try:
            verify(target, note, signature, key, fingerprint, current)
        except ValueError as error:
            if reason not in str(error):
                raise
        else:
            raise AssertionError(f"expected rejection for {reason}")

    sign()
    result = verify(artifact, note, signature, key, pin, 1)
    rejected("rollback", current=2)
    rejected("rollback", current=3)
    rejected("wrong trusted key", fingerprint="0" * 64)
    other = folder / "changed"
    other.mkdir()
    changed = other / artifact.name
    changed.write_bytes(b"altered")
    rejected("wrong artifact", target=changed)
    note.write_bytes(note.read_bytes().replace(b"virt-aarch64", b"topaz"))
    rejected("metadata signature")
    sign()
    rejected("wrong artifact")
    return result


class SignedArtifactTests(unittest.TestCase):
    def test_trust_chain(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "orca-aarch64.tar"
            path.write_bytes(b"fixture only")
            self.assertEqual(exercise(Path(tmp), path)["sequence"], 2)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        print(exercise(Path(tmp), Path(sys.argv[1])))
