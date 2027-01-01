"""Negative and positive parser fixtures. None of these fixtures boots a VM."""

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
sys.path[:0] = [str(ROOT / name) for name in ("scripts/build", "tests/boot", "tests/integration")]
import kernel
import qemu_preview
import qemu_preview_test
import virt_boot
import virt_init
import virt_services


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

    def test_preview_rejects_foreign_modules(self):
        fields = ("build_id", "revision", "source_sha256", "release")
        info = {k: self.info[k] for k in fields}
        info.update(origin="orca", image_sha256=self.info["image"]["sha256"])
        bundle = {"inputs": {"kernel": info}, "modules": []}
        qemu_preview.check_kernel(bundle, self.image)
        with self.assertRaisesRegex(ValueError, "modules"):
            qemu_preview.check_kernel(dict(bundle, modules=["kernel/evdev.ko.gz"]), self.image)
        info["revision"] = "f" * 40
        with self.assertRaisesRegex(ValueError, "build ID"):
            qemu_preview.check_kernel(bundle, self.image)

    def test_preview_reference_is_pinned_and_local(self):
        prior = "a" * 64
        self.write(source_sha256=prior)
        pinned = self.base.parent / (self.base.name + "-pin.json")
        self.addCleanup(pinned.unlink)
        fields = ("build_id", "revision", "release")
        expected = {key: self.info[key] for key in fields} | {
            "origin": "orca-reference", "source_sha256": prior, "image_sha256": kernel.digest(self.image)}
        pinned.write_text(json.dumps({
            "checksums_sha256": kernel.digest(self.base / "SHA256SUMS"),
            "configs": {name: kernel.digest(kernel.KERNEL / name) for name in ("common.config", "virt.config")},
            "kernel": expected,
        }))
        with patch.object(kernel, "REFERENCE", pinned):
            with self.assertRaisesRegex(ValueError, "sources"):
                kernel.verify(self.base, "virt", True)
            self.assertEqual(kernel.preview_reference(self.base), expected)
            with patch.dict(os.environ, GITHUB_ACTIONS="true"), self.assertRaisesRegex(ValueError, "local only"):
                kernel.preview_reference(self.base)
            self.write(source_sha256=prior, revision="c" * 40)
            with self.assertRaisesRegex(ValueError, "unrecognized reference"):
                kernel.preview_reference(self.base)


class GuestChecks(unittest.TestCase):
    def test_preview_network_is_opt_in(self):
        offline = qemu_preview.command()
        self.assertIn("-nic", offline)
        self.assertEqual(offline[offline.index("-nic") + 1], "none")
        self.assertNotIn("-netdev", offline)
        self.assertNotIn("orca_preview_net=1", offline[-1])
        network = qemu_preview.command(network=True)
        self.assertNotIn("-nic", network)
        self.assertEqual(network[network.index("-netdev") + 1],
                         "user,id=orca,restrict=on,ipv6=off,dhcpstart=10.0.2.15")
        self.assertIn("virtio-net-device,netdev=orca", network)
        self.assertIn("orca_preview_net=1", network[-1])
        steps = ["ORCA network: " + step for step in qemu_preview_test.NETWORK_STEPS]
        lease = qemu_preview_test.DHCP_LEASE + ", lease time 86400"
        qemu_preview_test.check_network("\r\n".join(steps[:2] + [lease] + steps[2:]), True)
        qemu_preview_test.check_network("", False)
        with self.assertRaisesRegex(ValueError, "missing QEMU DHCP lease"):
            qemu_preview_test.check_network("\n".join(steps + [lease]), True)
        with self.assertRaisesRegex(ValueError, "state sequence"):
            qemu_preview_test.check_network("\n".join(steps), False)

    def test_dependency_order_and_rejections(self):
        dep = "kernel/ui.ko.gz: kernel/base.ko.gz\nkernel/base.ko.gz:\n"
        self.assertEqual(virt_init.module_paths(dep, ["ui", "base"]), ["kernel/base.ko.gz", "kernel/ui.ko.gz"])
        for text in (dep + dep, dep + "kernel/alias/ui.ko.gz:", dep.replace("base.ko.gz:", "base.ko.gz: kernel/ui.ko.gz"),
                     dep.splitlines()[0], dep.replace("kernel/base", "kernel/../base"), dep.replace("kernel/", "/tmp/")):
            with self.subTest(text=text), self.assertRaises(ValueError):
                virt_init.module_paths(text, ["ui"])

    def test_service_evidence_requires_both_boots(self):
        release = "fixture-orca"
        sample = "virt: read back 12582912 bytes, swap sample 4096 bytes"
        text = ""
        for action, end in virt_boot.ACTIONS:
            text += "\n".join(["Linux version " + release + " (fixture)", *virt_boot.STEPS[:1],
                               *virt_services.STEPS[:-1], sample, virt_services.STEPS[-1], *virt_boot.STEPS[1:],
                               "ORCA " + action, end, ""])
        self.assertEqual(virt_services.check(text, release), [4096, 4096])
        for wrong in (text.replace(release, "other", 1), text.replace(sample, "", 1), text + "NETDEV WATCHDOG",
                      text.replace("4096", "0", 1), text.replace("4096", "16777217", 1), text + "Kernel panic",
                      text.replace(virt_services.STEPS[1], "", 1), text.replace(virt_services.STEPS[2], "", 1)):
            with self.assertRaises(ValueError):
                virt_services.check(wrong, release)

    def test_preview_console_rejects_tty_failure(self):
        steps = qemu_preview_test.BOOT_STEPS
        self.assertTrue(qemu_preview_test.check_serial("\r\n".join(steps)))
        self.assertFalse(qemu_preview_test.check_serial("\n".join(steps[:-1])))
        self.assertFalse(qemu_preview_test.check_serial("\n".join(reversed(steps))))
        for error in ("Failed to open tty (Permission denied)", "ORCA framebuffer 640,504", "Kernel panic",
                      "ORCA preview stopped: Memasang SquashFS Qt (exit 1)"):
            with self.assertRaises(ValueError):
                qemu_preview_test.check_serial(error)

    def test_preview_preserves_failed_start_log(self):
        console, log = io.BytesIO(), io.BytesIO()
        command = [sys.executable, "-c", "import sys; print('booting', flush=True); "
                   "print('failed', file=sys.stderr); sys.exit(7)"]
        with tempfile.TemporaryDirectory() as folder:
            result = qemu_preview.run_logged(command, folder, os.environ, log, console)
        self.assertEqual(result, 7)
        self.assertEqual(console.getvalue(), b"booting\nfailed\n")
        self.assertEqual(log.getvalue(), console.getvalue())
