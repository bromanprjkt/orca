"""Format, integrity and safety checks only. Fixtures do not boot a phone."""

import gzip
import hashlib
import io
import json
import lzma
import os
from pathlib import Path
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zlib
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import kernel
import topaz_kernel as boot
import topaz_userland as session


def read_newc(data):
    entries = {}
    offset = 0
    while offset < len(data):
        if data[offset:offset + 6] != b"070701":
            raise ValueError("wrong newc magic")
        header = data[offset + 6:offset + 110]
        fields = [int(header[i:i + 8], 16) for i in range(0, 104, 8)]
        end = offset + 110 + fields[11]
        name = data[offset + 110:end - 1].decode()
        start = (end + 3) & ~3
        if name in entries or data[end - 1] != 0 or fields[2] != 0:
            raise ValueError("invalid newc member")
        entries[name] = (fields[1], fields[3], fields[9:11], data[start:start + fields[6]])
        offset = (start + fields[6] + 3) & ~3
    if offset != len(data) or list(entries)[-1] != "TRAILER!!!":
        raise ValueError("missing or truncated trailer")
    return entries


class TopazUserlandTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.config = self.base / "kernel.config"
        self.options = session.CONFIG.read_text() + "CONFIG_ARM64=y\nCONFIG_ARM_PSCI_FW=y\nCONFIG_ARM_GIC_V3=y\n"
        self.options += "CONFIG_ARCH_USE_MEMREMAP_PROT=y\nCONFIG_SERIAL_EARLYCON=y\nCONFIG_FONT_8x16=y\n"
        self.options += "CONFIG_SERIAL_CORE=y\nCONFIG_SERIAL_CORE_CONSOLE=y\n"
        self.config.write_text(self.options)

    def test_reject_external_init_storage_and_wrong_profiles(self):
        session.check_config(self.config)
        for text in (kernel.inputs("virt"), kernel.inputs("topaz"), session.CONFIG.read_text(),
                     self.options.replace(session.ARCHIVE, "foreign.cpio"),
                     self.options.replace("# CONFIG_BLOCK is not set", "CONFIG_BLOCK=y"),
                     self.options.replace("CMDLINE_FORCE=y", "CMDLINE_FORCE=n"),
                     self.options.replace("INITRAMFS_FORCE=y", "INITRAMFS_FORCE=n"),
                     self.options.replace("# CONFIG_SECTION_MISMATCH_WARN_ONLY is not set",
                                          "CONFIG_SECTION_MISMATCH_WARN_ONLY=y"),
                     self.options + "CONFIG_SCSI_UFS_QCOM=y\n", self.options + "CONFIG_MMC_BLOCK=m\n"):
            self.config.write_text(text)
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_require_visible_boot_diagnostics_and_bounded_smp(self):
        values = kernel.parse_config(self.options)
        self.assertEqual(values["QCOM_TOPAZ_BOOTFB"], "y")
        self.assertEqual(values["ARM64_VA_BITS_48"], "y")
        self.assertEqual(values["SMP"], "y")
        self.assertEqual(values["NR_CPUS"], "8")
        for argument in ("earlycon=topazfb", "console=tty0", "panic=0", "maxcpus=8",
                         "clk_ignore_unused", "pd_ignore_unused"):
            self.assertIn(argument, values["CMDLINE"].strip('"').split())
        for key, value in (("QCOM_TOPAZ_BOOTFB", "n"), ("ARM64_VA_BITS_48", "n"), ("LOG_BUF_SHIFT", "17"),
                           ("SERIAL_CORE", "n"), ("SERIAL_CORE_CONSOLE", "n"), ("SERIAL_EARLYCON", "n"),
                           ("SMP", "n"), ("NR_CPUS", "512")):
            self.config.write_text(self.options + f"CONFIG_{key}={value}\n")
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_geni_requires_runtime_pm_without_system_suspend(self):
        values = kernel.parse_config(self.options)
        self.assertEqual(values["PM"], "y")
        self.assertEqual(values["SUSPEND"], "n")
        for extra in ("CONFIG_PM=n\n", "CONFIG_SUSPEND=y\n"):
            self.config.write_text(self.options + extra)
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_usb_debug_profile_keeps_host_and_storage_disabled(self):
        values = kernel.parse_config(self.options)
        for name in ("QCOM_TOPAZ_USB", "USB_GADGET", "USB_DWC3", "USB_DWC3_GADGET",
                     "USB_DWC3_QCOM", "USB_G_SERIAL", "DEBUG_FS",
                     "PHY_QCOM_USB_SNPS_FEMTO_V2"):
            self.assertEqual(values[name], "y")
            self.config.write_text(self.options + f"CONFIG_{name}=n\n")
            with self.assertRaises(ValueError):
                session.check_config(self.config)
        self.assertEqual(values["U_SERIAL_CONSOLE"], "n")
        self.assertNotIn("console=ttyGS0", values["CMDLINE"])
        self.assertEqual(values["USB"], "n")
        self.assertEqual(values["BLOCK"], "n")
        self.assertEqual(values["SUSPEND"], "n")
        self.assertEqual(values["REGULATOR"], "n")
        self.assertEqual({name for name, value in values.items()
                          if name.startswith("PINCTRL_") and value == "y"},
                         {"PINCTRL_MSM", "PINCTRL_KHAJE", "PINCTRL_QCOM_SPMI_PMIC"})

    def test_native_keys_require_pmic_gpio_and_input_drivers(self):
        values = kernel.parse_config(self.options)
        for name in ("SPMI", "SPMI_MSM_PMIC_ARB", "MFD_SPMI_PMIC", "PINCTRL_QCOM_SPMI_PMIC",
                     "INPUT_PM8941_PWRKEY", "INPUT_KEYBOARD", "KEYBOARD_GPIO", "INPUT_EVDEV"):
            self.assertEqual(values[name], "y")
            self.config.write_text(self.options + f"CONFIG_{name}=n\n")
            with self.assertRaises(ValueError):
                session.check_config(self.config)
        self.assertNotIn("ignore_loglevel", values["CMDLINE"])

    def test_gpucc_port_is_separate_from_the_ram_session(self):
        self.assertNotEqual(kernel.parse_config(self.options).get("SM_GPUCC_6225"), "y")
        self.assertIn(kernel.GPU_CLOCKS[0], kernel.SOURCES)
        self.assertIn(kernel.GPU_CLOCKS[1], kernel.SOURCES)
        for profile in ("topaz", "tapas"):
            self.assertEqual(kernel.parse_config(kernel.inputs(profile))["SM_GPUCC_6225"], "y")
            self.assertEqual(kernel.objects_for(profile)["SM_GPUCC_6225"],
                             "drivers/clk/qcom/gpucc-khaje.o")

    def archive(self, client=None):
        base = io.BytesIO()
        with tarfile.open(fileobj=base, mode="w") as tar:
            for name, body in (("etc/inittab", session.rootfs.INITTAB.read_bytes()), ("etc/shadow", b"locked")):
                item = tarfile.TarInfo(name)
                item.mode, item.gid = (0o640, 42) if name.endswith("shadow") else (0o644, 0)
                item.size = len(body)
                tar.addfile(item, io.BytesIO(body))
        base.seek(0)
        raw = io.BytesIO()
        with tarfile.open(fileobj=base, mode="r:") as tar:
            session.write_archive(tar, raw, "test", client)
        return raw.getvalue()

    def compressed(self, raw):
        env = dict(os.environ, XZ_OPT="", XZ_DEFAULTS="")
        return subprocess.check_output(["xz", *session.XZ_OPTIONS, "--stdout"], input=raw, env=env, timeout=30)

    def test_arm64_xz_roundtrip_and_reproducibility(self):
        raw = self.archive()
        path = self.base / session.ARCHIVE
        data = self.compressed(raw)
        self.assertEqual(data, self.compressed(raw))
        self.assertEqual(lzma.decompress(data), raw)
        path.write_bytes(data)
        self.assertEqual(session.archive_info(path), dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest()))

    def test_reject_wrong_xz_filters_damage_truncation_and_trailing_data(self):
        raw = self.archive()
        good = self.compressed(raw)
        path = self.base / session.ARCHIVE
        bad_crc = bytearray(good)
        bad_crc[-5] ^= 1
        variants = (b"not an archive", good[:7], good[:-1], good + b"extra", good + good, bad_crc,
                    lzma.compress(raw, check=lzma.CHECK_CRC32, preset=6),
                    lzma.compress(raw, check=lzma.CHECK_CRC64, preset=6))
        for data in variants:
            path.write_bytes(data)
            with self.subTest(length=len(data)), self.assertRaises(ValueError):
                session.archive_info(path)
        path.write_bytes(good)
        with patch.object(session, "RAW_LIMIT", len(raw) - 1), self.assertRaisesRegex(ValueError, "budget"):
            session.archive_info(path)

    def test_compression_pins_and_kernel_decoder(self):
        info = session.compression()
        self.assertEqual(info["filters"], ["arm64", "lzma2"])
        self.assertEqual(info["check"], "crc32")
        self.assertEqual(info["dictionary_bytes"], 64 * 1024 ** 2)
        self.assertEqual(info["encoder"], "5.4.5")
        self.assertEqual(set(info["packages"]), {"xz-utils", "liblzma5"})
        self.config.write_text(self.options.replace("CONFIG_XZ_DEC_ARM64=y", "CONFIG_XZ_DEC_ARM64=n"))
        with self.assertRaisesRegex(ValueError, "XZ_DEC_ARM64"):
            session.check_config(self.config)

    def test_reject_different_dictionary_with_valid_block_crc(self):
        good = self.compressed(self.archive())
        path = self.base / session.ARCHIVE
        end = 12 + (good[12] + 1) * 4
        for dictionary in (0x1a, 0x1e):
            block = bytearray(good[12:end])
            block[6] = dictionary
            block[-4:] = zlib.crc32(block[:-4]).to_bytes(4, "little")
            path.write_bytes(good[:12] + block + good[end:])
            with self.subTest(dictionary=dictionary), self.assertRaisesRegex(ValueError, "64 MiB"):
                session.archive_info(path)

    def test_busybox_openrc_console_and_no_preview(self):
        raw = self.archive()
        self.assertEqual(raw, self.archive())
        entries = read_newc(raw)
        self.assertEqual(entries["init"], (stat.S_IFLNK | 0o777, 0, [0, 0], b"sbin/init"))
        self.assertEqual(entries["dev/console"][:3], (stat.S_IFCHR | 0o600, 0, [5, 1]))
        self.assertEqual(entries["dev/null"][2], [1, 3])
        self.assertEqual(entries["etc/shadow"][:2], (stat.S_IFREG | 0o640, 42))
        self.assertEqual(entries["etc/inittab"][3].splitlines()[-1], b"::once:/bin/sh /sbin/orca-session")
        self.assertNotIn(b"/preview/", raw)
        self.assertFalse(any(n.startswith("opt/orca") for n in entries))
        self.assertEqual(entries["sbin/orca-session"][3], session.SESSION.read_bytes())
        self.assertEqual(entries["sbin/orca-usb-log"][:2], (stat.S_IFREG | 0o700, 0))
        self.assertEqual(entries["sbin/orca-usb-log"][3], session.USB_LOG.read_bytes())
        self.assertIn(session.USB_LOG, session.SOURCES)
        subprocess.run(["sh", "-n", session.SESSION], check=True)
        subprocess.run(["sh", "-n", session.USB_LOG], check=True)
        self.assertNotEqual(subprocess.run(["sh", session.SESSION]).returncode, 0)

    def test_graphical_overlay_modes_and_links(self):
        client = self.base / "client"
        for name in ("bin/orca-shell", "lib/ld-musl-aarch64.so.1", "fonts.conf"):
            path = client / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"test")
        entries = read_newc(self.archive(client))
        self.assertEqual(entries["opt/orca/bin/orca-shell"][0], stat.S_IFREG | 0o755)
        self.assertEqual(entries["opt/orca/lib/ld-musl-aarch64.so.1"][0], stat.S_IFREG | 0o755)
        self.assertEqual(entries["opt/orca/fonts.conf"][0], stat.S_IFREG | 0o644)
        self.assertIn("platforms/libqlinuxfb.so", session.PLUGINS)
        self.assertNotIn("platforms/libqxcb.so", session.PLUGINS)
        (client / "link").symlink_to(self.config)
        with self.assertRaisesRegex(ValueError, "symlink"):
            self.archive(client)

    def test_reject_archive_corruption_and_cross_profile_manifest(self):
        folder = self.base / "stage"
        folder.mkdir()
        (folder / session.CONFIG.name).write_bytes(session.CONFIG.read_bytes())
        path = folder / session.ARCHIVE
        path.write_bytes(self.compressed(self.archive()))
        info = {"shell": None, "storage": "ram"}
        (folder / "manifest.json").write_text(json.dumps(session.manifest(folder, info)))
        (folder / "SHA256SUMS").write_text(kernel.checksums(folder))
        session.verify(folder, info)
        with self.assertRaises(ValueError):
            session.verify(folder, {**info, "storage": "userdata"})
        path.write_bytes(b"damaged")
        with self.assertRaisesRegex(ValueError, "checksums"):
            session.verify(folder, info)
        (folder / "SHA256SUMS").write_text(kernel.checksums(folder))
        with self.assertRaisesRegex(ValueError, "XZ"):
            session.verify(folder, info)

    def image_fixture(self):
        archive = self.base / session.ARCHIVE
        archive.write_bytes(b"unique test data")
        image = self.base / "Image"
        data = bytearray(1024 * 1024)
        data[56:60] = b"ARMd"
        data += b"Linux version " + session.RELEASE.encode() + b" IKCFG_ST"
        data += gzip.compress(self.config.read_bytes()) + b"IKCFG_ED"
        struct.pack_into("<3Q", data, 8, 0, (len(data) + archive.stat().st_size + 4095) & ~4095, 10)
        image.write_bytes(data + archive.read_bytes())
        return image, archive, data

    def test_require_one_copy_of_the_matching_initramfs(self):
        image, archive, data = self.image_fixture()
        boot.check_image(image, self.config, archive)
        for count in (0, 2):
            image.write_bytes(data + archive.read_bytes() * count)
            with self.assertRaisesRegex(ValueError, "embedded"):
                boot.check_image(image, self.config, archive)

    def test_kernel_manifest_rejects_wrong_attempt_and_device_claims(self):
        image, archive, _ = self.image_fixture()
        folder = self.base / "bundle"
        folder.mkdir()
        config = folder / "kernel.config"
        config.write_bytes(self.config.read_bytes())
        (folder / "Image").write_bytes(image.read_bytes())
        (folder / "build.log").write_text("format test fixture\n")
        pins = json.loads(kernel.LOCK.read_text())["profiles"]["ubuntu-24.04"]
        info = dict(project="ORCA", profile="topaz-userland", target="aarch64", revision="f" * 40,
                    build_id="topaz-ffffffffffff-1-2", release=session.RELEASE, kernel=kernel.SPEC["linux"],
                    source_sha256=boot.digest_files(ROOT, boot.SOURCES), archive_sha256=kernel.digest(archive),
                    image=boot.check_image(image, self.config, archive), implementation="IN_PROGRESS",
                    verification="COMPILED", device="NOT_TESTED", boot="NOT_TESTED",
                    tools={k: {"sha256": pins[k + "_sha256"]} for k in ("clang", "lld")})

        def check(**updates):
            (folder / "manifest.json").write_text(json.dumps({**info, **updates}))
            (folder / "SHA256SUMS").write_text(kernel.checksums(folder))
            return boot.verify(folder, archive)

        with patch.dict(os.environ, GITHUB_ACTIONS="true", GITHUB_SHA=info["revision"],
                        GITHUB_RUN_ID="1", GITHUB_RUN_ATTEMPT="2"):
            self.assertEqual(check(), info["build_id"])
            for change in (dict(build_id="topaz-ffffffffffff-1-1"), dict(profile="virt"),
                           dict(archive_sha256="0" * 64), dict(boot="VERIFIED"), dict(device="PHYSICAL_DEVICE_TESTED")):
                with self.subTest(change=change), self.assertRaises(ValueError):
                    check(**change)

    def test_boot_v4_alignment_header_and_budget(self):
        image = self.base / "kernel"
        for size in (4095, 4096, 4097):
            image.write_bytes(b"x" * size)
            path = self.base / f"{size}.lab"
            boot.package(image, path)
            data = path.read_bytes()
            self.assertEqual(data[:8], b"ANDROID!")
            self.assertEqual(struct.unpack_from("<I", data, 8)[0], size)
            self.assertEqual(struct.unpack_from("<II", data, 16), (0, 1584))
            self.assertEqual(struct.unpack_from("<I", data, 40)[0], 4)
            self.assertEqual(data[44:4096], bytes(4096 - 44))
            self.assertEqual(data[4096:4096 + size], image.read_bytes())
            offset = 4096 + ((size + 4095) & ~4095)
            self.assertEqual(data[4096 + size:offset], bytes(-size % 4096))
            length = struct.unpack_from("<I", data, 12)[0]
            self.assertEqual(list(read_newc(gzip.decompress(data[offset:offset + length]))), ["TRAILER!!!"])
            self.assertEqual(len(data), offset + 4096)
            with self.assertRaises(FileExistsError):
                boot.package(image, path)
        with image.open("wb") as stream:
            stream.truncate(boot.BOOT_LIMIT - 8191)
        with self.assertRaisesRegex(ValueError, "limit"):
            boot.boot_sections(image)
