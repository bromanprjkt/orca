"""Parser and host process-supervision fixtures. No guest is booted by this suite."""

import copy
import gzip
import hashlib
import io
import json
from pathlib import Path
import signal
import stat
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import native_boot as boot

RELEASE = "7.3.11-orca"
CONSOLE = ("Parser fixture only. This text was not produced by a boot.\n"
           "[    0.000000] Linux version " + RELEASE + " (fixture compiler)\n"
           "[    0.400000] Run /sbin/init as init process\n"
           "OpenRC 0.64.3 is starting up ORCA (aarch64)\n"
           "ORCA_NATIVE_CORE_READY kernel=" + RELEASE + "\n"
           "ORCA_NATIVE_DEFAULT_READY kernel=" + RELEASE + "\n").encode()


def checksum(data):
    return hashlib.sha256(data).hexdigest()


def newc(name, mode, data=b"", *, inode=1, links=1, uid=0, gid=0, major=0, minor=0):
    encoded = name.encode() + b"\0"
    fields = (inode, mode, uid, gid, links, 0, len(data), 0, 0, major, minor, len(encoded), 0)
    header = b"070701" + b"".join(b"%08x" % field for field in fields) + encoded
    return header + bytes(-len(header) % 4) + data + bytes(-len(data) % 4)


def filesystem_fixture(directory):
    """Create matching archive structures containing plain parser-test bytes."""
    config = copy.deepcopy(boot.configuration())
    init = b"Parser-only init bytes. Never executed.\n"
    config["cpio_generated"]["init_sha256"] = checksum(init)
    records = [(".", stat.S_IFDIR | 0o755, b""),
               ("dev", stat.S_IFDIR | 0o755, b""),
               ("etc", stat.S_IFDIR | 0o755, b""),
               ("usr", stat.S_IFDIR | 0o755, b""),
               ("usr/bin", stat.S_IFDIR | 0o755, b""),
               ("etc/os-release", stat.S_IFREG | 0o644, b"ID=orca\n"),
               ("usr/bin/orca-power", stat.S_IFREG | 0o755, b"parser-only program\n"),
               ("usr/bin/sh", stat.S_IFLNK | 0o777, b"orca-power")]
    tar_path = directory / "rootfs.tar"
    with tarfile.open(tar_path, "w:") as archive:
        for name, mode, data in records:
            item = tarfile.TarInfo("./" + name)
            item.mode = stat.S_IMODE(mode)
            if stat.S_ISDIR(mode):
                item.type = tarfile.DIRTYPE
            elif stat.S_ISLNK(mode):
                item.type = tarfile.SYMTYPE
                item.linkname = data.decode()
            else:
                item.size = len(data)
            archive.addfile(item, io.BytesIO(data) if item.isfile() else None)
    cpio_path = directory / "rootfs.cpio.gz"
    payload = b"".join(newc(name, mode, data, inode=index)
                       for index, (name, mode, data) in enumerate(records, 1))
    payload += newc("init", stat.S_IFREG | 0o755, init, inode=20)
    payload += newc("dev/console", stat.S_IFCHR | 0o622, inode=21, major=5, minor=1)
    payload += newc("TRAILER!!!", 0, inode=0)
    cpio_path.write_bytes(gzip.compress(payload, mtime=0))
    return tar_path, cpio_path, config, payload


def boot_fixture(output):
    """Build parser evidence for verifier mutation tests, without starting QEMU."""
    output.mkdir()
    config = boot.configuration()
    pins = json.loads(boot.qemu_host.LOCK.read_text())
    version = pins["qemu"]["version"]
    inputs = {"release": RELEASE, "revision": "a" * 40}
    report = {"fixture": "parser-only, no QEMU execution", "project": "ORCA",
              "target": "aarch64", "machine": "virt", "verification": "EMULATOR_TESTED",
              "device": "NOT_TESTED", "native_ui": False, "source_sha256": boot.source_digest(),
              "profile": config, "inputs": inputs, "args": boot.arguments(config),
              "qemu": {"origin": config["qemu_host_origin"], "recipe": pins, "host_source_sha256": boot.host_tools.source_digest(),
                       "host_manifest_sha256": "b" * 64,
                       "version": "QEMU emulator version " + version + " (parser fixture)",
                       "binary_sha256": config.get("qemu_binary_sha256", "a" * 64)},
              "boots": []}
    for number in range(1, 3):
        (output / f"console-{number}.log").write_bytes(CONSOLE)
        report["boots"].append({"number": number, "console_bytes": len(CONSOLE),
                                "host_stop": "host-sigterm", "qemu_exit_code": -signal.SIGTERM,
                                "checks": boot.check_console(CONSOLE, RELEASE)})
    (output / "manifest.json").write_text(json.dumps(report))
    (output / "SHA256SUMS").write_text(boot.checksums(output))
    return report, inputs


class NativeBootTests(unittest.TestCase):
    def test_profile_has_no_guest_disks_network_or_image_mutation(self):
        config = boot.configuration()
        args = boot.arguments(config)
        self.assertEqual(config["cold_boots"], 2)
        self.assertIn("rdinit=/sbin/init", args[-1])
        self.assertEqual(args[args.index("-nic") + 1], "none")
        self.assertIn("-nodefaults", args)
        self.assertFalse(any(option in args for option in ("-drive", "-blockdev", "-netdev", "-fsdev")))
        self.assertIn("source-built", config["qemu_host_origin"])
        self.assertFalse(config["target_prebuilt_packages"])
        self.assertEqual(config["cpio_generated"]["init_sha256"],
                         "b2b964a5b67f90fece2c83dad0986ae44189fc1b7128c5ed9a38c0ca38e89c90")

    def test_console_parser_requires_kernel_pid1_and_both_ready_events(self):
        result = boot.check_console(CONSOLE, RELEASE)
        self.assertEqual(result["runlevel"], "default")
        self.assertFalse(result["native_ui"])
        colored = CONSOLE.replace(b"ORCA_NATIVE_CORE_READY", b"\x1b[32mORCA_NATIVE_CORE_READY\x1b[0m")
        colored = colored.replace(b"\n", b"\r\n")
        self.assertEqual(boot.check_console(colored, RELEASE), result)
        default = b"ORCA_NATIVE_DEFAULT_READY kernel=" + RELEASE.encode() + b"\n"
        core = b"ORCA_NATIVE_CORE_READY kernel=" + RELEASE.encode() + b"\n"
        mutations = [CONSOLE.replace(default, b""), CONSOLE.replace(core, b""),
                     CONSOLE.replace(default, core).replace(core, default, 1),
                     CONSOLE.replace(b"Run /sbin/init as init process", b"Run /bin/sh as init process"),
                     CONSOLE.replace(RELEASE.encode(), b"7.3.11-other"),
                     CONSOLE + default, CONSOLE + b"Linux version " + RELEASE.encode() + b" (again)\n",
                     CONSOLE + b"ORCA_NATIVE_UNKNOWN\n"]
        for text in mutations:
            with self.subTest(text=text[-130:]), self.assertRaises(ValueError):
                boot.check_console(text, RELEASE)
        self.assertFalse(boot.ready(CONSOLE[:-1], RELEASE))
        self.assertTrue(boot.ready(CONSOLE, RELEASE))

    def test_console_rejects_guest_failures_even_after_readiness(self):
        for failure in (b"Kernel panic", b"Oops:", b"BUG:", b"segfault", b"ERROR:",
                        b"ORCA_NATIVE_DEFAULT_FAILED", b"Attempted to kill init", b" [ !! ]"):
            with self.subTest(failure=failure), self.assertRaises(ValueError):
                boot.check_console(CONSOLE + failure + b"\n", RELEASE)
        with self.assertRaisesRegex(ValueError, "limit"):
            boot.check_console(CONSOLE + b"x" * boot.MAXIMUM_LOG, RELEASE)

    def test_tar_and_cpio_match_only_with_expected_generated_records(self):
        with tempfile.TemporaryDirectory() as temporary:
            tar_path, cpio_path, config, _ = filesystem_fixture(Path(temporary))
            self.assertEqual(boot.check_initramfs(tar_path, cpio_path, config), 10)
            with self.assertRaisesRegex(ValueError, "bootstrap"):
                boot.check_initramfs(tar_path, cpio_path, boot.configuration())

    def test_cpio_detects_payload_metadata_symlink_and_bootstrap_changes(self):
        with tempfile.TemporaryDirectory() as temporary:
            tar_path, cpio_path, config, payload = filesystem_fixture(Path(temporary))
            for original, changed in ((b"ID=orca", b"ID=evil"),
                                      (b"parser-only program", b"changed-bad program"),
                                      (b"orca-power\0", b"other-prog\0"),
                                      (b"Parser-only init bytes", b"Changed-bad init bytes")):
                with self.subTest(original=original):
                    self.assertIn(original, payload)
                    self.assertEqual(len(original), len(changed))
                    cpio_path.write_bytes(gzip.compress(payload.replace(original, changed), mtime=0))
                    with self.assertRaises(ValueError):
                        boot.check_initramfs(tar_path, cpio_path, config)
            uid_changed = bytearray(payload)
            uid_changed[22:30] = b"00000001"
            cpio_path.write_bytes(gzip.compress(uid_changed, mtime=0))
            with self.assertRaisesRegex(ValueError, "contents differ"):
                boot.check_initramfs(tar_path, cpio_path, config)

    def test_cpio_parser_rejects_unsafe_records_truncation_and_extra_archives(self):
        with tempfile.TemporaryDirectory() as temporary:
            _, path, _, valid = filesystem_fixture(Path(temporary))
            trailer = newc("TRAILER!!!", 0, inode=0)
            records = [newc("../escape", stat.S_IFREG | 0o644, b"x") + trailer,
                       newc("same", stat.S_IFREG | 0o644) * 2 + trailer,
                       newc("fifo", stat.S_IFIFO | 0o600) + trailer,
                       newc("emptylink", stat.S_IFLNK | 0o777) + trailer,
                       newc("zerolink", stat.S_IFREG | 0o644, links=0) + trailer,
                       valid[:100], valid[:-5], valid + b"nonzero", valid + valid,
                       valid.replace(b"070701", b"070702", 1)]
            for data in records:
                with self.subTest(data=data[:25]):
                    path.write_bytes(gzip.compress(data, mtime=0))
                    with self.assertRaises(ValueError):
                        boot.cpio_inventory(path)
            path.write_bytes(gzip.compress(valid, mtime=0))
            with self.assertRaisesRegex(ValueError, "size limit"):
                boot.cpio_inventory(path, maximum=200)

    def test_cpio_hardlinks_share_data_and_reject_conflicting_records(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "hardlinks.cpio.gz"
            trailer = newc("TRAILER!!!", 0, inode=0)
            payload = newc("first", stat.S_IFREG | 0o644, inode=12, links=2)
            payload += newc("second", stat.S_IFREG | 0o644, b"shared bytes", inode=12, links=2)
            path.write_bytes(gzip.compress(payload + trailer, mtime=0))
            records = boot.cpio_inventory(path)
            self.assertEqual(records["first"], records["second"])
            for extra in (newc("third", stat.S_IFREG | 0o644, b"different", inode=12, links=3),
                          newc("third", stat.S_IFREG | 0o600, inode=12, links=3)):
                path.write_bytes(gzip.compress(payload + extra + trailer, mtime=0))
                with self.assertRaisesRegex(ValueError, "hardlink"):
                    boot.cpio_inventory(path)

    def test_tar_inventory_resolves_hardlinks_and_rejects_cycles(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "hardlinks.tar"
            with tarfile.open(path, "w:") as archive:
                regular = tarfile.TarInfo("first")
                regular.size = 4
                archive.addfile(regular, io.BytesIO(b"data"))
                link = tarfile.TarInfo("second")
                link.type, link.linkname = tarfile.LNKTYPE, "first"
                archive.addfile(link)
            records = boot.tar_inventory(path)
            self.assertEqual(records["first"], records["second"])
            for target in ("second", "absent", "../escape"):
                with tarfile.open(path, "w:") as archive:
                    link.linkname = target
                    archive.addfile(link)
                with self.subTest(target=target), self.assertRaises(ValueError):
                    boot.tar_inventory(path)

    def test_host_capture_fixture_is_stopped_after_readiness(self):
        # This is a host Python process fixture, not QEMU or target boot proof.
        program = "import os,time; os.write(1," + repr(CONSOLE) + "); time.sleep(30)"
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            result = boot.run_console([sys.executable, "-c", program], work, work / "console.log",
                                      RELEASE, timeout=3, settle=0.05)
            self.assertEqual(result["host_stop"], "host-sigterm")
            self.assertEqual(result["qemu_exit_code"], -signal.SIGTERM)
            self.assertEqual((work / "console.log").read_bytes(), CONSOLE)

    def test_host_capture_preserves_output_on_timeout_early_exit_and_overflow(self):
        cases = (("import os,time; os.write(1,b'waiting\\n'); time.sleep(30)", 2, 512, TimeoutError),
                 ("print('early exit',flush=True)", 2, 512, ValueError),
                 ("import os,time; os.write(1,b'x'*100); time.sleep(30)", 2, 16, ValueError))
        for program, timeout, maximum, error in cases:
            with self.subTest(program=program), tempfile.TemporaryDirectory() as temporary:
                work = Path(temporary)
                path = work / "console.log"
                with self.assertRaises(error):
                    boot.run_console([sys.executable, "-c", program], work, path, RELEASE,
                                     timeout=timeout, settle=0.05, maximum=maximum)
                self.assertTrue(path.is_file())
                self.assertLessEqual(path.stat().st_size, maximum)
                self.assertGreater(path.stat().st_size, 0)

    def test_verifier_rechecks_console_inputs_and_manifest_fields(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            output = root / "boot"
            original, inputs = boot_fixture(output)
            with patch.object(boot, "checked_inputs", return_value=inputs):
                self.assertEqual(boot.verify(root / "base", root / "kernel", output), original)
                mutations = [("device", "PHYSICAL_DEVICE_TESTED"), ("verification", "COMPILED"),
                             ("native_ui", True), ("source_sha256", "0" * 64),
                             ("inputs", dict(inputs, revision="b" * 40)),
                             ("args", original["args"] + ["-drive", "file=host-disk"]),
                             ("boots", original["boots"][:1]),
                             ("qemu", dict(original["qemu"], recipe={})),
                             ("qemu", dict(original["qemu"], binary_sha256="0" * 64)),
                             ("qemu", dict(original["qemu"], binary_sha256="unknown"))]
                for key, value in mutations:
                    with self.subTest(key=key):
                        report = copy.deepcopy(original)
                        report[key] = value
                        (output / "manifest.json").write_text(json.dumps(report))
                        (output / "SHA256SUMS").write_text(boot.checksums(output))
                        with self.assertRaises(ValueError):
                            boot.verify(root / "base", root / "kernel", output)
                (output / "manifest.json").write_text(json.dumps(original))
                (output / "console-2.log").write_bytes(CONSOLE.replace(b"DEFAULT_READY", b"DEFAULT_FAILED"))
                (output / "SHA256SUMS").write_text(boot.checksums(output))
                with self.assertRaises(ValueError):
                    boot.verify(root / "base", root / "kernel", output)

    def test_verifier_rejects_changed_checksum_and_extra_failure_artifact(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            output = root / "boot"
            _, inputs = boot_fixture(output)
            with patch.object(boot, "checked_inputs", return_value=inputs):
                (output / "console-1.log").write_bytes(CONSOLE + b"changed\n")
                with self.assertRaisesRegex(ValueError, "checksum"):
                    boot.verify(root / "base", root / "kernel", output)
                (output / "SHA256SUMS").write_text(boot.checksums(output))
                (output / "failure.json").write_text("{}")
                with self.assertRaisesRegex(ValueError, "artifact set"):
                    boot.verify(root / "base", root / "kernel", output)

    def test_preparation_failure_is_persisted_and_never_verified(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            output = root / "boot"
            with patch.object(boot, "checked_inputs", return_value={"release": RELEASE}), \
                    patch.object(boot.qemu_host, "prepare",
                                 side_effect=RuntimeError("fixture dependency unavailable")), \
                    patch.object(boot.os, "geteuid", return_value=1000):
                with self.assertRaisesRegex(RuntimeError, "dependency unavailable"):
                    boot.run(root / "base", root / "kernel", output)
            failure = json.loads((output / "failure.json").read_text())
            self.assertEqual(failure["verification"], "FAILED")
            self.assertEqual(failure["stage"], "prepare QEMU host tools")
            self.assertFalse((output / "manifest.json").exists())

    def test_kernel_and_userspace_must_be_compiled_from_one_revision_and_uapi(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            base_directory, kernel_directory = root / "base", root / "kernel"
            base_directory.mkdir()
            kernel_directory.mkdir()
            for name in ("manifest.json", "rootfs.tar", "rootfs.cpio.gz"):
                (base_directory / name).write_text("parser fixture")
            for name in ("manifest.json", "Image"):
                (kernel_directory / name).write_text("parser fixture")
            revision = "a" * 40
            base = {"verification": "COMPILED", "revision": revision,
                    "build_id": "native-fixture", "source_sha256": "b" * 64,
                    "recipe": {"linux_headers": {"version": "7.3.11", "sha256": "c" * 64}}}
            image = {"revision": revision, "build_id": "kernel-fixture", "source_sha256": "d" * 64,
                     "release": RELEASE, "kernel": {"version": "7.3.11", "sha256": "c" * 64}}
            with patch.object(boot.native_base, "verify", return_value=base) as base_verify, \
                    patch.object(boot.kernel, "verify", return_value=image) as kernel_verify, \
                    patch.object(boot, "check_initramfs", return_value=20) as filesystem_verify:
                result = boot.checked_inputs(base_directory, kernel_directory)
                self.assertEqual(result["revision"], revision)
                self.assertEqual(result["filesystem_records"], 20)
                base_verify.assert_called_once_with(base_directory)
                kernel_verify.assert_called_once_with(kernel_directory, "virt", image=True)
                filesystem_verify.assert_called_once()
                for wrong in (dict(base, verification="CONFIGURATION_ONLY"), dict(base, revision=None),
                              dict(base, revision="e" * 40),
                              dict(base, recipe={"linux_headers": {"version": "7.3.10",
                                                                   "sha256": "c" * 64}}),
                              dict(base, recipe={"linux_headers": {"version": "7.3.11",
                                                                   "sha256": "f" * 64}})):
                    with self.subTest(wrong=wrong):
                        base_verify.return_value = wrong
                        with self.assertRaises(ValueError):
                            boot.checked_inputs(base_directory, kernel_directory)


if __name__ == "__main__":
    unittest.main()
