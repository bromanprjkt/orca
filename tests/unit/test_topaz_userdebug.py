"""Format, integrity and safety checks only. Fixtures do not boot a phone."""

import gzip
import io
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tarfile
import tempfile
import textwrap
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import kernel
import topaz_kernel as boot
import topaz_userdebug as session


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


class TopazUserdebugTests(unittest.TestCase):
    def test_graphical_image_reserves_space_for_wayland_and_firefox(self):
        self.assertEqual(session.image_size(dict(shell=None)), 512 * 1024 ** 2)
        graphical = dict(shell=dict(platform="wayland"))
        self.assertEqual(session.image_size(graphical), 2 * 1024 ** 3)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / session.IMAGE
            path.touch()
            with path.open("r+b") as output:
                output.truncate(session.SIZE)
            with self.assertRaisesRegex(ValueError, "size"):
                session.check_ext4(path, graphical)

    def test_adreno_compositor_packages_the_dma_buf_client_integration(self):
        self.assertIn("wayland-graphics-integration-server/"
                      "libqt-wayland-compositor-linux-dmabuf-v1.so", session.PLUGINS)
        source = session.SESSION.read_text()
        gpu = source.split("run_adreno() (", 1)[1].split(")", 1)[0]
        setting = "export QT_WAYLAND_CLIENT_BUFFER_INTEGRATION=linux-dmabuf-v1"
        self.assertIn(setting, gpu)
        self.assertEqual(source.count(setting), 1)
        self.assertNotIn("QT_WAYLAND_IGNORE_BIND_DISPLAY", source)

    def test_userdebug_exposes_the_existing_nonroot_terminal(self):
        source = (ROOT / "system/userdebug/topaz-session.sh").read_text()
        command = source.split("run_shell() {\n", 1)[1].split("\n}", 1)[0]
        self.assertIn("--user orca --no-new-privs", command)
        self.assertIn("--boot --terminal --performance-cores", command)
        self.assertIn("--wayland-server", command)
        self.assertIn("ORCA_WINDOW_SYSTEM=wayland", source)

    def test_radio_start_is_bounded_and_runs_after_readonly_discovery(self):
        source = session.SESSION.read_text()
        start = source.index("if [ -x /sbin/orca-radio-firmware ]; then")
        end = source.index("find_keys() {", start)
        radio = source[start:end]
        self.assertLess(radio.index(" discover >>"), radio.index(" start-modem >>"))
        self.assertIn("timeout -s TERM -k 2 30", radio)
        self.assertIn("timeout -s TERM -k 2 45", radio)
        self.assertIn(") &", radio)
        self.assertNotIn("retry", radio)
        self.assertIn("network registration unverified", radio)

    def test_ci_preserves_preparation_failure_and_its_exit_status(self):
        workflow = (ROOT / ".github/workflows/build-kernel.yml").read_text()
        section = workflow.split("- name: Compile Linux for the verified ext4 root on UFS\n", 1)[1]
        run = section.split("        run: |\n", 1)[1].split("      - uses:", 1)[0]
        command = textwrap.dedent(run)
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            script = work / "scripts/build/topaz_kernel.py"
            script.parent.mkdir(parents=True)
            script.write_text("import sys\nprint('preparation failed fixture', file=sys.stderr)\nsys.exit(23)\n")
            result = subprocess.run(["bash", "-e", "-c", command],
                                    cwd=work, env=os.environ | {"INCLUDE_QT": "true"},
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 23)
            self.assertIn("preparation failed fixture", (work / "out/logs/topaz-kernel-stage.log").read_text())
            self.assertFalse((work / "out/kernel").exists())
        upload = section.split("name: topaz-kernel-log-", 1)[1].split("      - uses:", 1)[0]
        self.assertIn("path: out/logs/topaz-kernel-stage.log", upload)
        self.assertIn("retention-days: 1", upload)
        self.assertIn("if: always() && hashFiles('out/logs/topaz-kernel-stage.log') != ''", section)

    def test_mobile_services_are_pinned_and_limited_to_the_graphical_account(self):
        mobile = session.mobile
        dependencies = mobile.specification()["packages"]
        self.assertFalse(dependencies.keys() & json.loads(session.rootfs.LOCK.read_text())["packages"].keys())
        self.assertFalse(any("firmware" in name for name in dependencies))
        for name in ("tzdata", "eudev", "dbus", "polkit", "modemmanager", "bluez", "networkmanager-wifi",
                     "networkmanager-wwan", "libfprint", "fprintd", "wpa_supplicant"):
            self.assertIn(name, dependencies)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            etc = root / "etc"
            for name in ("polkit-1/rules.d", "NetworkManager/conf.d", "init.d"):
                (etc / name).mkdir(parents=True)
            for name in ("passwd", "group", "shadow"):
                (etc / name).touch()
            for level, names in mobile.SERVICES.items():
                (etc / "runlevels" / level).mkdir(parents=True)
                for name in names:
                    (etc / "init.d" / name).touch()
            mobile.configure(root)
            self.assertIn("orca:x:1000:1000:orca:/home/orca:/sbin/nologin", (etc / "passwd").read_text())
            self.assertIn("orca:!:", (etc / "shadow").read_text())
            rule = etc / "udev/rules.d/99-orca-controls.rules"
            self.assertEqual(rule.read_bytes(), mobile.DEVICE_RULES.read_bytes())
            self.assertEqual(rule.stat().st_mode & 0o777, 0o644)
            self.assertIn('SUBSYSTEM=="backlight"', rule.read_text())
            self.assertIn('KERNEL=="controlC0"', rule.read_text())
            self.assertNotIn('MODE="0666"', rule.read_text())
            for service in mobile.INIT_SCRIPTS:
                path = etc / "runlevels/default" / service.name
                self.assertTrue(path.is_symlink())
                self.assertEqual(path.read_bytes(), service.read_bytes())
                self.assertEqual(path.stat().st_mode & 0o777, 0o755)
            self.assertFalse((etc / "machine-id").exists())
            self.assertEqual((root / "var/lib/misc/openrc-shutdowntime").stat().st_mtime, 1798675200)
            self.assertEqual((root / "var/lib/misc/openrc-shutdowntime").stat().st_mode & 0o777, 0o600)
            self.assertNotIn('"org.freedesktop.NetworkManager.settings.modify.system"', mobile.RULE.read_text())
            with self.assertRaisesRegex(ValueError, "conflicting passwd"):
                mobile.configure(root)

    def test_mobile_configuration_reuses_the_locked_alpine_ntp_account(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            etc = root / "etc"
            for name in ("polkit-1/rules.d", "NetworkManager/conf.d", "init.d"):
                (etc / name).mkdir(parents=True)
            values = {"passwd": "ntp:x:123:123:NTP:/var/empty:/sbin/nologin\n",
                      "group": "ntp:x:123:\n", "shadow": "ntp:!::0:::::\n"}
            for name, text in values.items():
                (etc / name).write_text(text)
            for level, names in session.mobile.SERVICES.items():
                (etc / "runlevels" / level).mkdir(parents=True)
                for name in names:
                    (etc / "init.d" / name).touch()
            session.mobile.configure(root)
            for name, text in values.items():
                entries = [entry for entry in (etc / name).read_text().splitlines() if entry.startswith("ntp:")]
                self.assertEqual(entries, [text.strip()])

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.config = self.base / "kernel.config"
        self.options = session.CONFIG.read_text() + "CONFIG_ARM64=y\nCONFIG_ARM_PSCI_FW=y\nCONFIG_ARM_GIC_V3=y\n"
        self.options += "CONFIG_ARCH_USE_MEMREMAP_PROT=y\nCONFIG_SERIAL_EARLYCON=y\nCONFIG_FONT_8x16=y\n"
        self.options += "CONFIG_SERIAL_CORE=y\nCONFIG_SERIAL_CORE_CONSOLE=y\n"
        self.config.write_text(self.options)

    def test_require_direct_ext4_on_userdata_and_reject_ram_profiles(self):
        session.check_config(self.config)
        for text in (kernel.inputs("virt"), kernel.inputs("topaz"), session.CONFIG.read_text(),
                     self.options.replace("PARTLABEL=userdata", "/dev/sda19"),
                     self.options.replace("CONFIG_BLOCK=y", "CONFIG_BLOCK=n"),
                     self.options.replace("CMDLINE_FORCE=y", "CMDLINE_FORCE=n"),
                     self.options.replace("# CONFIG_BLK_DEV_INITRD is not set", "CONFIG_BLK_DEV_INITRD=y"),
                     self.options.replace("# CONFIG_SECTION_MISMATCH_WARN_ONLY is not set",
                                          "CONFIG_SECTION_MISMATCH_WARN_ONLY=y"),
                     self.options + "CONFIG_SCSI_UFS_QCOM=n\n", self.options + "CONFIG_MMC_BLOCK=m\n"):
            self.config.write_text(text)
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_storage_is_built_in_and_kernel_ignores_external_ramdisks(self):
        values = kernel.parse_config(self.options)
        for key in ("BLOCK", "BLK_DEV_SD", "SCSI_UFS_QCOM", "ARM_SMMU", "PHY_QCOM_QMP_UFS",
                    "EFI_PARTITION", "EXT4_FS", "DEVTMPFS_MOUNT"):
            self.assertEqual(values[key], "y")
            self.config.write_text(self.options.replace(f"CONFIG_{key}=y", f"CONFIG_{key}=m"))
            with self.assertRaises(ValueError):
                session.check_config(self.config)
        self.assertEqual(values["BLK_DEV_INITRD"], "n")
        self.assertNotIn("INITRAMFS_SOURCE", values)
        for token in ("root=PARTLABEL=userdata", "rootfstype=ext4", "rootwait=30", "ro", "init=/sbin/orca-init"):
            self.assertIn(token, values["CMDLINE"].strip('"').split())
        self.assertNotIn("rdinit=", values["CMDLINE"])

    def test_require_visible_boot_diagnostics_and_bounded_smp(self):
        values = kernel.parse_config(self.options)
        wait = int(re.search(r"rootwait=([0-9]+)", values["CMDLINE"]).group(1))
        self.assertTrue(0 < int(values["DRIVER_DEFERRED_PROBE_TIMEOUT"]) < wait)
        self.assertEqual(values["QCOM_TOPAZ_BOOTFB"], "y")
        self.assertEqual(values["ARM64_VA_BITS_48"], "y")
        self.assertEqual(values["SMP"], "y")
        self.assertEqual(values["NR_CPUS"], "8")
        for argument in ("earlycon=topazfb", "keep_bootcon", "console=tty0", "panic=0", "maxcpus=8",
                         "clk_ignore_unused", "pd_ignore_unused"):
            self.assertIn(argument, values["CMDLINE"].strip('"').split())
        self.config.write_text(self.options.replace(" keep_bootcon", ""))
        with self.assertRaisesRegex(ValueError, "CMDLINE"):
            session.check_config(self.config)
        for key, value in (("QCOM_TOPAZ_BOOTFB", "n"), ("ARM64_VA_BITS_48", "n"), ("LOG_BUF_SHIFT", "17"),
                           ("SERIAL_CORE", "n"), ("SERIAL_CORE_CONSOLE", "n"), ("SERIAL_EARLYCON", "n"),
                           ("SMP", "n"), ("NR_CPUS", "512")):
            self.config.write_text(self.options + f"CONFIG_{key}={value}\n")
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_fbcon_keeps_the_early_console_character_size(self):
        values = kernel.parse_config(self.options)
        arguments = values["CMDLINE"].strip('"').split()
        self.assertEqual([arg for arg in arguments if arg.startswith("fbcon=")], ["fbcon=font:TER16x32"])
        for key in ("FRAMEBUFFER_CONSOLE", "FONTS", "FONT_TER16x32"):
            self.assertEqual(values[key], "y")
            self.config.write_text(self.options.replace(f"CONFIG_{key}=y", f"# CONFIG_{key} is not set"))
            with self.assertRaisesRegex(ValueError, key):
                session.check_config(self.config)
        self.config.write_text(self.options.replace(" fbcon=font:TER16x32", ""))
        with self.assertRaisesRegex(ValueError, "CMDLINE"):
            session.check_config(self.config)

    def test_geni_requires_runtime_pm_without_system_suspend(self):
        values = kernel.parse_config(self.options)
        self.assertEqual(values["PM"], "y")
        self.assertEqual(values["SUSPEND"], "n")
        for extra in ("CONFIG_PM=n\n", "CONFIG_SUSPEND=y\n"):
            self.config.write_text(self.options + extra)
            with self.assertRaises(ValueError):
                session.check_config(self.config)

    def test_usb_debug_profile_keeps_host_disabled_and_internal_storage_enabled(self):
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
        self.assertEqual(values["BLOCK"], "y")
        self.assertEqual(values["SUSPEND"], "n")
        self.assertEqual(values["REGULATOR"], "y")
        self.assertEqual({name for name, value in values.items()
                          if name.startswith("PINCTRL_") and value == "y"},
                         {"PINCTRL_MSM", "PINCTRL_KHAJE", "PINCTRL_QCOM_SPMI_PMIC"})

    def test_native_keys_require_pmic_gpio_and_input_drivers(self):
        values = kernel.parse_config(self.options)
        for name in ("SPMI", "SPMI_MSM_PMIC_ARB", "MFD_SPMI_PMIC", "PINCTRL_QCOM_SPMI_PMIC",
                     "POWER_RESET", "POWER_RESET_QCOM_PON",
                     "INPUT_PM8941_PWRKEY", "INPUT_KEYBOARD", "KEYBOARD_GPIO", "INPUT_EVDEV"):
            self.assertEqual(values[name], "y")
            self.config.write_text(self.options + f"CONFIG_{name}=n\n")
            with self.assertRaises(ValueError):
                session.check_config(self.config)
        self.assertNotIn("ignore_loglevel", values["CMDLINE"])

    def test_runtime_driver_candidates_require_their_linux_subsystems(self):
        values = kernel.parse_config(self.options)
        required = ("SPMI_PMIC_CLKDIV", "IIO", "QCOM_SPMI_ADC5", "THERMAL", "THERMAL_HWMON",
                    "QCOM_SPMI_TEMP_ALARM", "QCOM_SPMI_ADC_TM5", "QCOM_TSENS", "NVMEM_QCOM_QFPROM",
                    "SOUND", "SND", "SND_PCM", "SND_SOC", "SND_SOC_QCOM", "QCOM_APR",
                    "SND_SOC_QDSP6", "SOUNDWIRE", "SOUNDWIRE_QCOM", "SND_SOC_WCD937X_SDW",
                    "DMADEVICES", "QCOM_BAM_DMA", "QCOM_GPI_DMA", "SPI", "SPI_QCOM_GENI",
                    "QCOM_SYSMON", "QCOM_RMTFS_MEM", "QCOM_PD_MAPPER", "RPMSG_CHAR",
                    "PWM", "NEW_LEDS", "LEDS_CLASS_MULTICOLOR", "LEDS_QCOM_LPG")
        for name in required:
            with self.subTest(option=name):
                self.assertEqual(values[name], "y")
                self.config.write_text(self.options + f"CONFIG_{name}=n\n")
                with self.assertRaisesRegex(ValueError, name):
                    session.check_config(self.config)
        for name in ("USB", "SUSPEND", "TYPEC", "CHARGER_BQ25890"):
            with self.subTest(option=name):
                self.assertEqual(values[name], "n")
                self.config.write_text(self.options + f"CONFIG_{name}=y\n")
                with self.assertRaisesRegex(ValueError, name):
                    session.check_config(self.config)

    def test_ufs_suppliers_are_required_before_root_mount(self):
        values = kernel.parse_config(self.options)
        for key in ("QCOM_TOPAZ_STORAGE", "INTERCONNECT_QCOM_KHAJE", "INTERCONNECT_QCOM_SMD_RPM",
                    "RPMSG_QCOM_GLINK_RPM", "QCOM_SMD_RPM", "QCOM_CLK_SMD_RPM", "QCOM_APCS_IPC",
                    "REGULATOR_QCOM_SMD_RPM", "ARM_SMMU_QCOM", "OF_OVERLAY",
                    "ARM_SMMU_DISABLE_BYPASS_BY_DEFAULT", "IOMMU_DEFAULT_DMA_STRICT"):
            self.assertEqual(values[key], "y")
            self.config.write_text(self.options.replace(f"CONFIG_{key}=y", f"CONFIG_{key}=m"))
            with self.assertRaisesRegex(ValueError, key):
                session.check_config(self.config)
        self.assertTrue(set(kernel.TOPAZ_STORAGE).issubset(kernel.SOURCES))

    def test_display_rails_keep_firmware_voltage_during_ufs_probe(self):
        overlay = next(path for path in kernel.TOPAZ_STORAGE if path.name == "topaz-ufs.dtso").read_text()
        for rail, voltage in ((4, 880000), (9, 1800000), (18, 1232000)):
            node = re.search(rf"\bl{rail}\s*\{{([^}}]+)\}};", overlay)
            self.assertIsNotNone(node)
            for prop in ("regulator-boot-on;", "regulator-always-on;",
                         f"regulator-min-microvolt = <{voltage}>;"):
                self.assertIn(prop, node[1])
            if rail == 9:
                self.assertIn('status = "disabled";', node[1])
                self.assertIn("regulator-max-microvolt = <1800000>;", node[1])
                self.assertIn("regulator-system-load = <62000>;", node[1])

    def test_khaje_interconnect_routes_match_firmware_endpoints(self):
        source = kernel.TOPAZ_STORAGE[0].read_text()
        ids = {name: int(value) for name, value in re.findall(r"\b([A-Z_]+) = (\d+)", source)}
        links = {}
        for line in re.findall(r"^KHAJE_NODE\(([^)]+)\);", source, re.M):
            name, node, width, master, slave, *targets = map(str.strip, line.split(","))
            self.assertNotIn(ids[node], links)
            self.assertIn(f"[{node}] = &{name},", source)
            links[ids[node]] = {ids[target] for target in targets}
        for route in ((29, 573, 17, 569, 3, 512), (0, 513, 18, 566, 8, 574), (0, 513, 18, 572),
                      (14, 564, 1, 512), (28, 573, 17, 569, 3, 512), (0, 513, 18, 566, 8, 558)):
            for src, dst in zip(route, route[1:]):
                self.assertIn(dst, links[src])
            self.assertIn(route[-1], links)

    def test_adreno_is_built_in_and_separate_from_abl_scanout(self):
        values = kernel.parse_config(self.options)
        self.assertIn("msm.separate_gpu_kms=1", values["CMDLINE"].strip('"').split())
        for key in ("SM_GPUCC_6225", "DRM_MSM", "QCOM_RPMPD", "ARM_SMMU", "QCOM_MDT_LOADER",
                    "QCOM_TOPAZ_GPU", "OF_OVERLAY", "ARM_SMMU_QCOM",
                    "NVMEM_QCOM_QFPROM", "QCOM_PAS", "FW_LOADER", "SYNC_FILE", "DRM_SIMPLEDRM"):
            self.assertEqual(values[key], "y")
            self.config.write_text(self.options.replace(f"CONFIG_{key}=y", f"CONFIG_{key}=n"))
            with self.assertRaisesRegex(ValueError, key):
                session.check_config(self.config)
        for key in ("DRM_MSM_GPU_SUDO", "DRM_MSM_DPU", "DRM_MSM_MDP4", "DRM_MSM_MDP5"):
            self.assertEqual(values[key], "n")
        self.assertIn(kernel.GPU_CLOCKS[0], kernel.SOURCES)
        self.assertIn(kernel.GPU_CLOCKS[1], kernel.SOURCES)
        for profile in ("topaz", "tapas"):
            self.assertEqual(kernel.parse_config(kernel.inputs(profile))["SM_GPUCC_6225"], "y")
            self.assertEqual(kernel.objects_for(profile)["SM_GPUCC_6225"],
                             "drivers/clk/qcom/gpucc-khaje.o")

    def test_pid_one_checks_actual_root_before_remount(self):
        for path in (session.INIT, session.SESSION, session.USB_LOG):
            subprocess.run(["sh", "-n", path], check=True)
            self.assertIn(path, session.SOURCES)
        text = session.INIT.read_text()
        self.assertLess(text.index("verify_root /proc"), text.index("remount,rw"))
        self.assertLess(text.index("remount,rw"), text.index("exec /sbin/init"))
        self.assertNotIn("mkfs", text)
        script = text[text.index("verify_root() {"):text.index("verify_root /proc")]
        block = self.base / "devices/platform/soc/4804000.ufshc/host0/target0:0:0/0:0:0:0/block/sdb/sdb9"
        block.mkdir(parents=True)
        dev = self.base / "dev/block/8:25"
        dev.parent.mkdir(parents=True)
        dev.symlink_to(block)
        (block / "partition").write_text("9")
        mounts = self.base / "mountinfo"
        line = "24 1 8:25 / / ro,relatime - ext4 /dev/root ro"

        def accepted(data=line, label="userdata"):
            (block / "uevent").write_text(f"DEVTYPE=partition\nPARTNAME={label}\n")
            mounts.write_text(data + "\n")
            return subprocess.run(["sh", "-ec", script + 'verify_root "$1" "$2"',
                                   "test", mounts, self.base]).returncode == 0

        self.assertTrue(accepted())
        for data in (line.replace('ext4', 'tmpfs'), line.replace('8:25', '8:23'), line.replace('ro,', 'rw,'),
                     line.replace(' / / ', ' / /data '), line + chr(10) + line):
            self.assertFalse(accepted(data))
        for label in ("userdata_a", "userdata_b", "system", "persist", ""):
            self.assertFalse(accepted(label=label))
        dev.unlink()
        dev.symlink_to(self.base / "devices/platform/other-disk")
        self.assertFalse(accepted())

    def test_build_and_check_unmounted_ext4(self):
        tar_path = self.base / "base.tar"
        with tarfile.open(tar_path, 'w:') as tar:
            for name in ("bin", "home", "etc", "sbin", "opt"):
                item = tarfile.TarInfo(name)
                item.type, item.mode = tarfile.DIRTYPE, 0o755
                tar.addfile(item)
            for name, body, mode in (("etc/inittab", session.rootfs.INITTAB.read_bytes(), 0o644),
                                     ("etc/shadow", b"locked", 0o640), ("bin/busybox", b"test", 0o755)):
                item = tarfile.TarInfo(name)
                item.mode, item.size = mode, len(body)
                tar.addfile(item, io.BytesIO(body))
        tree = self.base / "tree"
        tree.mkdir()
        session.populate(tar_path, tree, "test", None, self.config)
        self.assertFalse((tree / "init").exists())
        self.assertIn("HOME=/home/orca", session.SESSION.read_text())
        self.assertIn("XDG_RUNTIME_DIR=/run/orca/session", session.SESSION.read_text())
        with patch.object(session, "SIZE", 32 * 1024 ** 2):
            path = self.base / session.IMAGE
            session.make_ext4(tree, path)
            info = dict(build_id="test", shell=None)
            session.check_ext4(path, info)
            with self.assertRaises(FileExistsError):
                session.make_ext4(tree, path)
            with self.assertRaisesRegex(ValueError, "orca-release"):
                session.check_ext4(path, dict(info, build_id="different"))
            with self.assertRaisesRegex(ValueError, "size"):
                session.check_ext4(path, dict(info, shell=True))
            session.tool("debugfs", "-w", "-R", "sif /home/orca uid 0", path)
            with self.assertRaisesRegex(ValueError, "metadata"):
                session.check_ext4(path, info)
            with path.open("r+b") as out:
                out.seek(1024 + 120)
                out.write(b"ANDROID")
            with self.assertRaisesRegex(ValueError, "superblock"):
                session.check_ext4(path, info)

    def image_fixture(self):
        archive = self.base / session.IMAGE
        archive.write_bytes(b"unique test data")
        image = self.base / "Image"
        data = bytearray(1024 * 1024)
        data[56:60] = b"ARMd"
        data += b"Linux version " + session.RELEASE.encode() + b" IKCFG_ST"
        data += gzip.compress(self.config.read_bytes()) + b"IKCFG_ED"
        struct.pack_into("<3Q", data, 8, 0, (len(data) + archive.stat().st_size + 4095) & ~4095, 10)
        image.write_bytes(data)
        return image, archive, data

    def test_image_uses_ext4_without_any_embedded_rootfs(self):
        image, userdata, _ = self.image_fixture()
        self.assertNotIn(userdata.read_bytes(), image.read_bytes())
        boot.check_image(image, self.config)
        self.config.write_text(self.options + 'CONFIG_INITRAMFS_SOURCE="another.cpio"' + chr(10))
        with self.assertRaisesRegex(ValueError, "initramfs"):
            boot.check_image(image, self.config)

    def test_kernel_manifest_rejects_wrong_attempt_and_device_claims(self):
        image, archive, _ = self.image_fixture()
        folder = self.base / "bundle"
        folder.mkdir()
        config = folder / "kernel.config"
        config.write_bytes(self.config.read_bytes())
        (folder / "Image").write_bytes(image.read_bytes())
        (folder / "build.log").write_text("format test fixture\n")
        pins = json.loads(kernel.LOCK.read_text())["profiles"]["ubuntu-24.04"]
        info = dict(project="ORCA", profile="topaz-userdebug", target="aarch64", revision="f" * 40,
                    build_id="topaz-ffffffffffff-1-2", release=session.RELEASE, kernel=kernel.SPEC["linux"],
                    source_sha256=boot.digest_files(ROOT, boot.SOURCES), userdata_sha256=kernel.digest(archive),
                    image=boot.check_image(image, self.config), implementation="IN_PROGRESS",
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
                           dict(userdata_sha256="0" * 64), dict(boot="VERIFIED"), dict(device="PHYSICAL_DEVICE_TESTED")):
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
