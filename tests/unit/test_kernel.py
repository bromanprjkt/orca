"""Verify ORCA kernel artifacts and reject mismatched source evidence."""
import gzip
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import kernel


class KernelArtifactTest(unittest.TestCase):
    def test_port_inputs_are_checked_before_copying_or_patching(self):
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)
            (source / "file.c").write_text("wrong input")
            with patch.dict(kernel.PORTS, {"fixture": ((), "fixture.patch")}, clear=True), \
                    patch.dict(kernel.SPEC, {"fixture": {"input_sha256": {"file.c": "0" * 64}}}), \
                    patch.object(kernel.subprocess, "run") as run:
                with self.assertRaisesRegex(ValueError, "patch input"):
                    kernel.apply_ports(source)
                run.assert_not_called()

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.config = self.base / "kernel.config"
        self.config.write_text(kernel.inputs("virt") + "CONFIG_ARM64=y\nCONFIG_ARM_PSCI_FW=y\n"
                               "CONFIG_ARM_GIC=y\nCONFIG_SECCOMP=y\n")
        self.image = self.base / "Image"
        header = bytearray(1024 * 1024)
        header[56:60] = b"ARMd"
        release = kernel.SPEC["linux"]["version"] + "-orca"
        self.image.write_bytes(header + f"Linux version {release} ".encode() + b"IKCFG_ST" +
                               gzip.compress(self.config.read_bytes()) + b"IKCFG_ED")
        (self.base / "build.log").write_text("artifact parser fixture\n")
        pins = json.loads(kernel.LOCK.read_text())["profiles"]["ubuntu-24.04"]
        self.info = dict(project="ORCA", profile="virt", target="aarch64", revision="b" * 40,
                         build_id="kernel-bbbbbbbbbbbb-100-1", kernel=kernel.SPEC["linux"], release=release,
                         pin_controller=None, fuel_gauge=None, qup_clocks=None, board_probe=None,
                         source_sha256=kernel.digest_files(ROOT, kernel.SOURCES),
                         implementation="IN_PROGRESS", verification="COMPILED", boot="NOT_TESTED", device="NOT_TESTED",
                         tools={k: {"sha256": pins[k + "_sha256"]} for k in ("clang", "lld")},
                         config=kernel.check_config(self.config, "virt"),
                         objects=dict.fromkeys(kernel.SPEC["objects"]["virt"].values(), "a" * 64),
                         image=kernel.image_info(self.image, self.config.read_bytes()))
        env = patch.dict(os.environ, GITHUB_ACTIONS="false")
        env.start()
        self.addCleanup(env.stop)
        self.write()

    def write(self, **changes):
        (self.base / "manifest.json").write_text(json.dumps(self.info | changes))
        (self.base / "SHA256SUMS").write_text(kernel.checksums(self.base))

    def test_profiles_and_files(self):
        self.assertEqual(kernel.verify(self.base, "virt", True), self.info)
        for target, image in (("virt", False), ("topaz", False), ("topaz", True), ("tapas", False),
                              ("tapas", True), ("unknown", False)):
            with self.subTest(target=target, image=image), self.assertRaises(ValueError):
                kernel.verify(self.base, target, image)
        (self.base / "vendor.ko").touch()
        with self.assertRaisesRegex(ValueError, "file set"):
            kernel.verify(self.base, "virt", True)

    def test_resigned_metadata_mismatches(self):
        for key, value in (("target", "x86_64"), ("profile", "topaz"), ("release", "7.3.11-0-lts"),
                           ("kernel", {}), ("source_sha256", "a" * 64), ("objects", {}), ("image", None),
                           ("boot", "VERIFIED"), ("device", "PHYSICAL_DEVICE_TESTED"), ("board_probe", {})):
            self.write(**{key: value})
            with self.subTest(field=key), self.assertRaises(ValueError):
                kernel.verify(self.base, "virt", True)

    def test_ci_attempt_must_match(self):
        with patch.dict(os.environ, GITHUB_ACTIONS="true", GITHUB_RUN_ID="100", GITHUB_RUN_ATTEMPT="1",
                        GITHUB_SHA=self.info["revision"]):
            kernel.verify(self.base, "virt", True)
            os.environ["GITHUB_RUN_ATTEMPT"] = "2"
            with self.assertRaisesRegex(ValueError, "CI run"):
                kernel.verify(self.base, "virt", True)

    def test_embedded_config_and_architecture(self):
        data = self.image.read_bytes()
        for payload in (data.replace(b"ARMd", b"bad!", 1), data.replace(b"-orca ", b"-test ", 1),
                        data[:-10], data.replace(b"IKCFG_ST", b"badstart", 1),
                        data.replace(b"\x1f\x8b\x08", b"xxx", 1)):
            self.image.write_bytes(payload)
            with self.assertRaises(ValueError):
                kernel.image_info(self.image, self.config.read_bytes())
        self.image.write_bytes(data)
        with self.assertRaisesRegex(ValueError, "Image/config"):
            kernel.image_info(self.image, self.config.read_bytes() + b"CONFIG_OTHER=y\n")
        self.config.write_text(self.config.read_text().replace("CONFIG_VIRTIO_NET=y", "CONFIG_VIRTIO_NET=m"))
        with self.assertRaisesRegex(ValueError, "VIRTIO_NET"):
            kernel.check_config(self.config, "virt")

    def test_phone_artifacts(self):
        preamble = self.image.read_bytes().split(b"IKCFG_ST", 1)[0]
        for profile, other in (("topaz", "tapas"), ("tapas", "topaz")):
            with self.subTest(profile=profile):
                output = self.base / profile
                output.mkdir()
                config = output / "kernel.config"
                config.write_text(kernel.inputs(profile) + "CONFIG_ARM64=y\nCONFIG_ARM_PSCI_FW=y\n"
                                  "CONFIG_ARM_GIC=y\nCONFIG_SECCOMP=y\n")
                (output / "build.log").write_text("phone artifact parser fixture\n")
                dtb = output / kernel.board_dtb(profile)
                fixture = (profile + " DTB fixture").encode()
                dtb.write_bytes(fixture)
                with patch.dict(kernel.BOARDS[profile], dtb_sha256=kernel.digest(dtb)):
                    info = self.info | dict(profile=profile, board_probe=kernel.BOARDS[profile],
                                            pin_controller=kernel.SPEC["pin_controller"],
                                            config=kernel.check_config(config, profile), image=None,
                                            objects=dict.fromkeys(kernel.object_targets(profile), "a" * 64))
                    info.update({port: kernel.SPEC[port] for port in kernel.PORTS})
                    manifest = output / "manifest.json"
                    checksums = output / "SHA256SUMS"
                    manifest.write_text(json.dumps(info))
                    checksums.write_text(kernel.checksums(output))
                    self.assertEqual(kernel.verify(output, profile, False), info)
                    with self.assertRaisesRegex(ValueError, "file set"):
                        kernel.verify(output, other, False)

                    image = output / "Image"
                    image.write_bytes(preamble + b"IKCFG_ST" + gzip.compress(config.read_bytes()) + b"IKCFG_ED")
                    info["image"] = kernel.image_info(image, config.read_bytes())
                    manifest.write_text(json.dumps(info))
                    checksums.write_text(kernel.checksums(output))
                    self.assertEqual(kernel.verify(output, profile, True), info)
                    with self.assertRaisesRegex(ValueError, "file set"):
                        kernel.verify(output, profile, False)

                    dtb.write_bytes(fixture + b"changed")
                    checksums.write_text(kernel.checksums(output))
                    with self.assertRaisesRegex(ValueError, "wrong board probe DTB"):
                        kernel.verify(output, profile, True)
