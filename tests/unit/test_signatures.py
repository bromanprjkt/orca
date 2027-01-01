"""Check the lab signature policy using OpenSSL's ML-DSA implementation."""

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/validation"))
import signed_artifact as signatures
from signed_artifact import metadata, verify


def backend(*arguments, input=None):
    return subprocess.check_output([os.environ.get("ORCA_OPENSSL", "openssl"), *arguments],
                                   input=input, stderr=subprocess.PIPE, timeout=10)


def public_key(private):
    return backend("pkey", "-pubout", input=private)


def sign(private, note, context=signatures.CONTEXT):
    return backend("pkeyutl", "-sign", "-rawin", "-pkeyopt", "context-string:" + context,
                   "-inkey", "/dev/stdin", "-in", note, input=private)


def exercise(folder, artifact):
    # Keep the disposable test private key in memory. No release credentials are used.
    private = backend("genpkey", "-algorithm", signatures.ALGORITHM)
    key = folder / "test.pub"
    key.write_bytes(public_key(private))
    pin = hashlib.sha256(key.read_bytes()).hexdigest()
    note = folder / "metadata.json"
    signature = folder / "signature"
    note.write_bytes(metadata(artifact, 2))

    def rejected(reason, target=artifact, fingerprint=pin, current=1):
        try:
            verify(target, note, signature, key, fingerprint, current)
        except ValueError as error:
            if reason not in str(error):
                raise
        else:
            raise AssertionError(f"expected rejection for {reason}")

    signature.write_bytes(sign(private, note))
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
    signature.write_bytes(sign(private, note))
    rejected("wrong artifact")
    return result


class SignedArtifactTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        self.artifact = self.folder / "orca-aarch64.tar"
        self.artifact.write_bytes(b"fixture only")
        self.note = self.folder / "metadata.json"
        self.note.write_bytes(metadata(self.artifact, 2))
        self.private = backend("genpkey", "-algorithm", signatures.ALGORITHM)
        self.key = self.folder / "test.pub"
        self.key.write_bytes(public_key(self.private))
        self.pin = hashlib.sha256(self.key.read_bytes()).hexdigest()
        self.signature = self.folder / "signature"
        self.signature.write_bytes(sign(self.private, self.note))

    def verify(self):
        return verify(self.artifact, self.note, self.signature, self.key, self.pin, 1)

    def test_trust_chain(self):
        nested = self.folder / "exercise"
        nested.mkdir()
        self.assertEqual(exercise(nested, self.artifact)["sequence"], 2)

    def test_fixed_schema_key_and_signature_policy(self):
        result = self.verify()
        self.assertEqual(result["schema"], 2)
        self.assertEqual(result["algorithm"], "ML-DSA-87")
        self.assertEqual(self.signature.stat().st_size, signatures.SIGNATURE_BYTES)
        encoded = backend("pkey", "-pubin", "-pubout", "-outform", "DER", input=self.key.read_bytes())
        self.assertEqual(len(encoded), signatures.PUBLIC_KEY_BYTES)
        self.assertTrue(encoded.startswith(signatures.PUBLIC_KEY_PREFIX))

    def test_tampered_truncated_and_oversized_signatures(self):
        valid = self.signature.read_bytes()
        altered = bytes([valid[0] ^ 1]) + valid[1:]
        for value, reason in ((altered, "metadata signature"), (valid[:64], "signature length"),
                              (valid[:-1], "signature length"), (valid + b"x", "unsafe input")):
            with self.subTest(length=len(value)):
                self.signature.write_bytes(value)
                with self.assertRaisesRegex(ValueError, reason):
                    self.verify()

    def test_domain_context_is_required(self):
        self.signature.write_bytes(sign(self.private, self.note, context="unrelated protocol"))
        with self.assertRaisesRegex(ValueError, "metadata signature"):
            self.verify()

    def test_legacy_ed25519_is_rejected(self):
        private = backend("genpkey", "-algorithm", "ED25519")
        self.key.write_bytes(public_key(private))
        self.pin = hashlib.sha256(self.key.read_bytes()).hexdigest()
        # A valid-length ML-DSA signature cannot make a legacy public key eligible.
        with self.assertRaisesRegex(ValueError, "trusted key must be ML-DSA-87"):
            self.verify()
        legacy = backend("pkeyutl", "-sign", "-rawin", "-inkey", "/dev/stdin",
                         "-in", self.note, input=private)
        self.signature.write_bytes(legacy)
        with self.assertRaisesRegex(ValueError, "signature length"):
            self.verify()

    def test_other_parameter_sets_are_rejected(self):
        for algorithm in ("ML-DSA-44", "ML-DSA-65"):
            with self.subTest(algorithm=algorithm):
                private = backend("genpkey", "-algorithm", algorithm)
                self.key.write_bytes(public_key(private))
                self.pin = hashlib.sha256(self.key.read_bytes()).hexdigest()
                with self.assertRaisesRegex(ValueError, "trusted key must be ML-DSA-87"):
                    self.verify()

    def test_legacy_schema_and_changed_algorithm_are_rejected(self):
        record = json.loads(self.note.read_bytes())
        for updates in ({"schema": 1}, {"algorithm": "ML-DSA-65"}):
            with self.subTest(updates=updates):
                body = json.dumps(record | updates, sort_keys=True, separators=(",", ":")) + "\n"
                self.note.write_text(body)
                self.signature.write_bytes(sign(self.private, self.note))
                with self.assertRaisesRegex(ValueError, "wrong artifact"):
                    self.verify()

    def test_noncanonical_and_duplicate_metadata_are_rejected(self):
        valid = self.note.read_bytes()
        variants = [valid.replace(b'{', b'{"schema":2,', 1),
                    json.dumps(json.loads(valid), indent=2).encode() + b"\n"]
        for body in variants:
            with self.subTest(body=body[:30]):
                self.note.write_bytes(body)
                self.signature.write_bytes(sign(self.private, self.note))
                with self.assertRaisesRegex(ValueError, "wrong artifact"):
                    self.verify()

    def test_missing_provider_fails_closed_without_verification(self):
        unavailable = subprocess.CompletedProcess([], 0, stdout=b"Ed25519", stderr=b"")
        with patch.object(signatures, "openssl", return_value=unavailable) as command:
            with self.assertRaisesRegex(ValueError, "ML-DSA-87 support is required"):
                self.verify()
        command.assert_called_once_with(["list", "-signature-algorithms"])

    def test_missing_binary_and_timeout_fail_closed(self):
        for failure in (FileNotFoundError("fixture"), subprocess.TimeoutExpired("openssl", 10)):
            with self.subTest(failure=type(failure).__name__):
                with patch.object(signatures.subprocess, "run", side_effect=failure):
                    with self.assertRaisesRegex(ValueError, "ML-DSA-87 support is required"):
                        self.verify()

    def test_invalid_public_key_is_rejected(self):
        self.key.write_bytes(b"invalid public key")
        self.pin = hashlib.sha256(self.key.read_bytes()).hexdigest()
        with self.assertRaisesRegex(ValueError, "trusted key must be ML-DSA-87"):
            self.verify()

    def test_symlinks_are_rejected(self):
        link = self.folder / "linked.pub"
        link.symlink_to(self.key.name)
        with self.assertRaisesRegex(ValueError, "unsafe input"):
            verify(self.artifact, self.note, self.signature, link, self.pin, 1)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        print(exercise(Path(tmp), Path(sys.argv[1])))
