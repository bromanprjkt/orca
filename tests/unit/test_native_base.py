import io
from contextlib import redirect_stderr
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import native_base as native


def synthetic_core_elf(*, needed=("libc.so",), interpreter="/lib/ld-musl-aarch64.so.1",
                       elf_type=3, machine=183, entry=0x1000, dynamic_path=None):
    """Build an ELF structure for readelf tests. The fixture is never executed."""
    strings = bytearray(b"\0")
    dynamic = []
    for library in needed:
        dynamic.append((1, len(strings)))
        strings.extend(library.encode() + b"\0")
    if dynamic_path:
        tag, path = dynamic_path
        dynamic.append((tag, len(strings)))
        strings.extend(path.encode() + b"\0")
    dynamic = [(5, 0x400), (10, len(strings)), *dynamic,
               (0x6ffffffb, 0x08000000 if entry else 0), (0, 0)]
    dynamic = b"".join(struct.pack("<QQ", tag, value) for tag, value in dynamic)
    data = bytearray(0x1004)
    headers = [(1, 5, 0, 0, 0, len(data), len(data), 0x1000),
               (2, 4, 0x300, 0x300, 0x300, len(dynamic), len(dynamic), 8)]
    if interpreter is not None:
        interpreter = interpreter.encode() + b"\0"
        headers.append((3, 4, 0x200, 0x200, 0x200, len(interpreter), len(interpreter), 1))
        data[0x200:0x200 + len(interpreter)] = interpreter
    data[:64] = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01" + b"\0" * 9,
                            elf_type, machine, 1, entry, 64, 0, 0, 64, 56, len(headers), 64, 0, 0)
    for index, header in enumerate(headers):
        struct.pack_into("<IIQQQQQQ", data, 64 + index * 56, *header)
    data[0x300:0x300 + len(dynamic)] = dynamic
    data[0x400:0x400 + len(strings)] = strings
    data[0x1000:] = bytes.fromhex("c0035fd6")
    return bytes(data)


def native_rootfs_records():
    """Return archive records for validator tests, without a runnable userspace."""
    program = synthetic_core_elf()
    files = {
        "etc/inittab": ((native.EXTERNAL / "inittab").read_bytes(), 0o644),
        "etc/os-release": (b"ID=orca\n", 0o644),
        "etc/passwd": (b"root:x:0:0:root:/root:/bin/sh\n", 0o644),
        "etc/shadow": (b"root:*:0:0:99999:7:::\n", 0o600),
        "etc/init.d/orca-native-check": ((native.EXTERNAL / "orca-native-check").read_bytes(), 0o755),
        "usr/bin/busybox": (program, 0o755),
        "usr/bin/orca-power": (program, 0o755),
        "usr/sbin/openrc": (program, 0o755),
        "usr/sbin/openrc-run": (program, 0o755),
        "usr/bin/rc-status": (program, 0o755),
        "usr/sbin/rc-service": (program, 0o755),
        "usr/lib/libc.so": (synthetic_core_elf(needed=(), interpreter=None, entry=0), 0o755),
        "usr/libexec/orca/native-ready": ((native.EXTERNAL / "native-ready").read_bytes(), 0o755),
        "usr/share/orca/platform-status": (b"architecture_status=MIGRATING\n"
                                            b"native_toolkit=not-implemented\n"
                                            b"native_runtime=not-implemented\n"
                                            b"android_environment=not-implemented\n", 0o644),
    }
    links = {"bin": "usr/bin", "lib": "usr/lib", "sbin": "usr/sbin",
             "usr/bin/sh": "busybox", "usr/sbin/init": "../bin/busybox",
             "usr/bin/stat": "busybox", "usr/bin/timeout": "busybox",
             "usr/lib/ld-musl-aarch64.so.1": "libc.so",
             "etc/runlevels/default/orca-native-check": "/etc/init.d/orca-native-check"}
    records = {}
    for name in ("etc", "etc/init.d", "etc/runlevels", "etc/runlevels/default", "usr",
                 "usr/bin", "usr/sbin", "usr/lib", "usr/libexec", "usr/libexec/orca",
                 "usr/share", "usr/share/orca"):
        item = tarfile.TarInfo(name)
        item.type = tarfile.DIRTYPE
        item.mode = 0o755
        records[name] = (item, None)
    for name, (content, mode) in files.items():
        item = tarfile.TarInfo(name)
        item.size = len(content)
        item.mode = mode
        records[name] = (item, content)
    for name, target in links.items():
        item = tarfile.TarInfo(name)
        item.type = tarfile.SYMTYPE
        item.linkname = target
        item.mode = 0o777
        records[name] = (item, None)
    return records



def native_component_records():
    records = native_rootfs_records()
    for name in ("usr/lib/orca", "usr/lib/orca/applications",
                 *("usr/lib/orca/applications/" + name for name in native.NATIVE_APPLICATIONS)):
        item = tarfile.TarInfo(name)
        item.type, item.mode = tarfile.DIRTYPE, 0o755
        records[name] = item, None
    files = {name: (synthetic_core_elf(), 0o755) for name in native.NATIVE_PROGRAMS}
    for application in native.NATIVE_APPLICATIONS:
        files["usr/lib/orca/applications/" + application + "/application.conf"] = (
            (ROOT / "applications/native" / application / "application.conf").read_bytes(), 0o644)
    for name, source in native.NATIVE_SCRIPTS.items():
        files[name] = source.read_bytes(), 0o755
    for name, (data, mode) in files.items():
        item = tarfile.TarInfo(name)
        item.size, item.mode = len(data), mode
        records[name] = item, data
    for name, target in native.NATIVE_RADIO_LINKS.items():
        item = tarfile.TarInfo(name)
        item.type, item.mode, item.linkname = tarfile.SYMTYPE, 0o777, target
        records[name] = item, None
    return records


def write_native_rootfs(path, records):
    with tarfile.open(path, "w:") as archive:
        for item, data in records.values():
            archive.addfile(item, io.BytesIO(data) if data is not None else None)


def refresh_native_checksums(directory):
    (directory / "SHA256SUMS").write_text("".join(
        f"{native.digest(path)}  {path.name}\n" for path in sorted(directory.iterdir())
        if path.name != "SHA256SUMS"))


def write_native_fixture(directory):
    directory.mkdir()
    source = native.source_digest()
    recipe = json.loads(native.LOCK.read_text())
    report = {"project": "ORCA", "target": recipe["target"], "kind": recipe["kind"],
              "source_sha256": source, "build_id": "native-" + source[:12],
              "verification": "CONFIGURATION_ONLY", "boot": "NOT_TESTED",
              "native_ui": False, "prebuilt_distribution_packages": False,
              "native_components": bool(recipe.get("native_components", False)),
              "revision": os.environ.get("GITHUB_SHA"), "recipe": recipe}
    (directory / "manifest.json").write_text(json.dumps(report))
    config = (native.EXTERNAL / "configs/orca_virt_defconfig").read_text()
    config += "\nBR2_TOOLCHAIN_BUILDROOT=y\nBR2_PACKAGE_BUSYBOX=y\nBR2_PACKAGE_OPENRC=y\n"
    (directory / "buildroot.config").write_text(config)
    (directory / "build.log").write_text("Configuration fixture only. No target build was run.\n")
    refresh_native_checksums(directory)
    return report


class NativeBaseTests(unittest.TestCase):
    def test_archive_metadata_does_not_deepcopy_owning_output_stream(self):
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary) / "source"
            source.write_bytes(b"real archive payload")
            output = Path(temporary) / "output.tar"
            with tarfile.open(output, "x:") as archive:
                archive.add(source, arcname="source", recursive=False,
                            filter=lambda item: native.stable_tar_metadata(item, 1798761600))
            with tarfile.open(output, "r:") as archive:
                item = archive.getmember("source")
                self.assertEqual((item.uid, item.gid, item.uname, item.gname, item.mtime),
                                 (0, 0, "root", "root", 1798761600))
                self.assertEqual(archive.extractfile(item).read(), source.read_bytes())

    def test_post_build_executable_mode_is_recorded_in_git(self):
        record = subprocess.check_output(
            ["git", "ls-files", "--stage", "--", "build/native/external/post-build.sh"],
            cwd=ROOT, text=True, timeout=10)
        self.assertEqual(record.split()[0], "100755")

    def test_build_failure_prints_bounded_tail_and_preserves_log_and_exit(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "build.log"
            errors = io.StringIO()
            source = ("import sys; print('x' * 40000); "
                      "[print('line-' + str(n)) for n in range(100)]; "
                      "print('post-build hook Permission denied'); sys.exit(126)")
            with path.open("w") as log, redirect_stderr(errors):
                with self.assertRaises(subprocess.CalledProcessError) as raised:
                    native.run_logged([sys.executable, "-c", source], dict(os.environ), log, 10)
            self.assertEqual(raised.exception.returncode, 126)
            self.assertIn("Permission denied", errors.getvalue())
            self.assertNotIn("line-0\n", errors.getvalue())
            self.assertLessEqual(len(errors.getvalue().splitlines()), 61)
            self.assertGreater(path.stat().st_size, 40000)

    def test_build_timeout_preserves_original_exception_and_partial_log(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "build.log"
            errors = io.StringIO()
            with path.open("w") as log, redirect_stderr(errors):
                with self.assertRaises(subprocess.TimeoutExpired):
                    native.run_logged([sys.executable, "-u", "-c",
                                       "import time; print('partial build log'); time.sleep(10)"],
                                      dict(os.environ), log, 0.2)
            self.assertIn("partial build log", path.read_text())
            self.assertIn("partial build log", errors.getvalue())

    def test_framework_rejects_changed_headers_incomplete_and_host_libraries(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            subprocess.run(["make", "-C", ROOT / "core", "BUILD_DIR=" + str(root / "core")],
                           check=True, capture_output=True, timeout=30)
            subprocess.run(["make", "-C", ROOT / "graphics", "BUILD_DIR=" + str(root / "graphics")],
                           check=True, capture_output=True, timeout=30)
            records = {"include/orca/power.h": (ROOT / "framework/include/orca/power.h").read_bytes(),
                       "include/orca/graphics.h": (ROOT / "framework/include/orca/graphics.h").read_bytes(),
                       "lib/liborca-core.a": (root / "core/liborca-core.a").read_bytes(),
                       "lib/liborca-graphics.a": (root / "graphics/liborca-graphics.a").read_bytes()}
            # These are real host libraries. They must never pass as an ARM64 SDK.
            for mutation in ("host-architecture", "header", "incomplete", "symlink", "empty-archive"):
                archive = root / (mutation + ".tar")
                with tarfile.open(archive, "x:") as output:
                    for name, data in records.items():
                        if mutation == "incomplete" and name == "include/orca/graphics.h":
                            continue
                        if mutation == "header" and name == "include/orca/power.h":
                            data += b"changed"
                        if mutation == "empty-archive" and name.endswith(".a"):
                            data = b"!<arch>\n"
                        entry = tarfile.TarInfo(name)
                        entry.mode = 0o644
                        entry.size = len(data)
                        if mutation == "symlink" and name == "include/orca/power.h":
                            entry.type, entry.linkname, entry.size = tarfile.SYMTYPE, "/tmp/header", 0
                            output.addfile(entry)
                        else:
                            output.addfile(entry, io.BytesIO(data))
                with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                    native.check_framework(archive)

    def test_platform_has_six_layers_and_optional_compatibility(self):
        platform = json.loads((ROOT / "build/platform/orca.json").read_text())
        layers = platform["layers"]
        self.assertEqual([layer["id"] for layer in layers],
                         ["kernel", "core", "framework", "ui", "runtime", "applications"])
        visited = set()
        for layer in layers:
            self.assertTrue(set(layer["depends"]) <= visited)
            visited.add(layer["id"])
        self.assertFalse(platform["compatibility"]["linux"]["required_for_native"])
        self.assertFalse(platform["compatibility"]["android"]["required_for_native"])
        self.assertTrue(platform["compatibility"]["android"]["isolated"])
        self.assertEqual(platform["native_api"]["stability"], "EXPERIMENTAL")

    def test_native_and_linux_source_pins_agree(self):
        spec = json.loads(native.LOCK.read_text())
        self.assertIn(spec["linux_headers"]["sha256"], (ROOT / "build/kernel/linux.json").read_text())
        for item in (spec["buildroot"], spec["openrc"]):
            self.assertRegex(item["sha256"], "^[0-9a-f]{64}$")
            self.assertTrue(item["url"].startswith("https://"))
        self.assertFalse(spec["prebuilt_distribution_packages"])
        self.assertFalse(spec["qt"])
        self.assertFalse(spec["native_ui"])
        self.assertIn(spec["openrc"]["version"], (native.EXTERNAL / "versions.mk").read_text())
        self.assertIn(spec["openrc"]["sha256"],
                      (native.EXTERNAL / "package/openrc/openrc.hash").read_text())

    def test_required_configuration_cannot_silently_change(self):
        config = (native.EXTERNAL / "configs/orca_virt_defconfig").read_text()
        config += "\nBR2_TOOLCHAIN_BUILDROOT=y\n"
        native.check_config(config)
        for original in ("BR2_INIT_OPENRC=y", "BR2_PACKAGE_ORCA_CORE=y",
                         "BR2_PACKAGE_ORCA_GRAPHICS=y", "BR2_PACKAGE_ORCA_NATIVE=y", "BR2_REPRODUCIBLE=y"):
            with self.subTest(option=original), self.assertRaises(ValueError):
                native.check_config(config.replace(original, ""))
        for forbidden in ("BR2_PACKAGE_QT6=y", "BR2_LINUX_KERNEL=y", "BR2_TARGET_ENABLE_ROOT_LOGIN=y"):
            with self.subTest(option=forbidden), self.assertRaises(ValueError):
                native.check_config(config + forbidden + "\n")

    def test_source_acquisition_checks_hash_and_normalizes_skeleton_link(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            source = work / "buildroot-test.tar.xz"
            with tarfile.open(source, "x:xz") as archive:
                entry = tarfile.TarInfo("buildroot-test/package/skeleton/skeleton/etc/runlevels/default/service")
                entry.type = tarfile.SYMTYPE
                entry.linkname = "/etc/init.d/service"
                archive.addfile(entry)
            spec = work / "source.json"
            spec.write_text(json.dumps({"buildroot": {"version": "test", "sha256": native.digest(source)}}))
            destination = work / "unpacked"
            destination.mkdir()
            with patch.object(native, "LOCK", spec):
                tree = native.acquire(destination, work)
                link = tree / "package/skeleton/skeleton/etc/runlevels/default/service"
                self.assertTrue(link.is_symlink())
                self.assertEqual(os.readlink(link), "../../init.d/service")
                source.write_bytes(b"changed source")
                with self.assertRaisesRegex(ValueError, "checksum"):
                    native.acquire(destination, work)

    def test_absolute_source_link_outside_skeleton_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            source = work / "buildroot-test.tar.xz"
            with tarfile.open(source, "x:xz") as archive:
                entry = tarfile.TarInfo("buildroot-test/escape")
                entry.type = tarfile.SYMTYPE
                entry.linkname = "/tmp"
                archive.addfile(entry)
            spec = work / "source.json"
            spec.write_text(json.dumps({"buildroot": {"version": "test", "sha256": native.digest(source)}}))
            with patch.object(native, "LOCK", spec), self.assertRaisesRegex(ValueError, "absolute source link"):
                native.acquire(work / "out", work)

    def test_post_build_writes_truthful_identity_and_keeps_init_contract(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for name in ("usr/bin", "usr/sbin", "usr/lib", "etc/runlevels/default"):
                (root / name).mkdir(parents=True, exist_ok=True)
            for name in ("bin", "sbin", "lib"):
                (root / name).symlink_to("usr/" + name, target_is_directory=True)
            (root / "usr/lib/os-release").write_text("ID=buildroot\n")
            (root / "etc/os-release").symlink_to("../usr/lib/os-release")
            sysv = root / "etc/runlevels/default/sysv-rcs"
            sysv.symlink_to("/etc/init.d/sysv-rcs")
            environment = dict(os.environ, ORCA_NATIVE_BUILD_ID="native-test",
                               BR2_EXTERNAL_ORCA_PATH=str(native.EXTERNAL))
            self.assertTrue(os.access(native.EXTERNAL / "post-build.sh", os.X_OK))
            subprocess.run([native.EXTERNAL / "post-build.sh", root], env=environment, check=True, timeout=10)
            identity = (root / "etc/os-release").read_text().splitlines()
            self.assertIn("ID=orca", identity)
            self.assertIn("BUILD_ID=native-test", identity)
            self.assertNotIn("ID_LIKE=alpine", identity)
            self.assertFalse((root / "etc/os-release").is_symlink())
            installed = (root / "etc/inittab").read_bytes().splitlines()
            self.assertEqual(installed, (native.EXTERNAL / "inittab").read_bytes().splitlines())
            self.assertLess(installed.index(b"::wait:/sbin/openrc default"),
                            installed.index(b"::wait:/usr/libexec/orca/native-ready"))
            self.assertEqual(os.readlink(root / "sbin/init"), "../bin/busybox")
            self.assertFalse(sysv.is_symlink())
            service = root / "etc/init.d/orca-native-check"
            self.assertEqual(service.read_bytes(), (native.EXTERNAL / "orca-native-check").read_bytes())
            self.assertTrue(service.stat().st_mode & 0o111)
            self.assertEqual((root / "etc/runlevels/default/orca-native-check").resolve(), service)
            ready = root / "usr/libexec/orca/native-ready"
            self.assertEqual(ready.read_bytes(), (native.EXTERNAL / "native-ready").read_bytes())
            self.assertTrue(ready.stat().st_mode & 0o111)
            status = (root / "usr/share/orca/platform-status").read_text()
            self.assertIn("native_toolkit=experimental", status)
            self.assertIn("native_ui_autostart=disabled", status)

    def test_native_readiness_requires_runlevel_services_pid1_and_hostname(self):
        # Controlled commands exercise the shell predicate. This does not boot OpenRC.
        with tempfile.TemporaryDirectory() as temporary:
            commands = Path(temporary)
            command = commands / "command-fixture"
            command.write_text('''#!/bin/sh
case "$0" in
    */rc-status)
        [ "$1" = --runlevel ] || exit 2
        printf '%s\\n' "$ORCA_READY_TEST_RUNLEVEL"
        ;;
    */rc-service)
        [ "$2" = status ] || exit 2
        [ "$1" != "$ORCA_READY_TEST_FAILED_SERVICE" ]
        ;;
    */readlink)
        [ "$1" = /proc/1/exe ] || exit 2
        printf '%s\\n' "$ORCA_READY_TEST_PID1"
        ;;
    */hostname) printf '%s\\n' "$ORCA_READY_TEST_HOSTNAME" ;;
    */uname) printf '%s\\n' fixture-kernel ;;
    *) exit 2 ;;
esac
''')
            command.chmod(0o755)
            for name in ("rc-status", "rc-service", "readlink", "hostname", "uname"):
                (commands / name).symlink_to(command.name)
            environment = dict(os.environ, PATH=str(commands), ORCA_READY_TEST_RUNLEVEL="default",
                               ORCA_READY_TEST_FAILED_SERVICE="", ORCA_READY_TEST_PID1="/usr/bin/busybox",
                               ORCA_READY_TEST_HOSTNAME="orca")
            cases = [("ready", {}), ("runlevel", {"ORCA_READY_TEST_RUNLEVEL": "boot"}),
                     ("pid1", {"ORCA_READY_TEST_PID1": "/sbin/openrc-init"}),
                     ("hostname", {"ORCA_READY_TEST_HOSTNAME": "buildroot"})]
            cases += [(service, {"ORCA_READY_TEST_FAILED_SERVICE": service})
                      for service in ("devfs", "sysfs", "hostname", "orca-native-check")]
            for name, changes in cases:
                result = subprocess.run(["/bin/sh", native.EXTERNAL / "native-ready"],
                                        env=environment | changes, capture_output=True, text=True, timeout=5)
                with self.subTest(case=name):
                    if name == "ready":
                        self.assertEqual(result.returncode, 0, result.stderr)
                        self.assertIn("ORCA_NATIVE_DEFAULT_READY kernel=fixture-kernel", result.stdout)
                        self.assertNotIn("ORCA_NATIVE_DEFAULT_FAILED", result.stdout)
                    else:
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn("ORCA_NATIVE_DEFAULT_FAILED", result.stdout)
                        self.assertNotIn("ORCA_NATIVE_DEFAULT_READY", result.stdout)

    def test_required_busybox_tools_are_enabled_and_checked_at_boot(self):
        options = set((native.EXTERNAL / "busybox.fragment").read_text().splitlines())
        self.assertTrue({"CONFIG_STAT=y", "CONFIG_FEATURE_STAT_FORMAT=y", "CONFIG_TIMEOUT=y"} <= options)
        # Host shell fixtures cover the predicate. The ARM64 VM runs the actual
        # BusyBox stat and timeout applets before Core/default readiness.
        source = (native.EXTERNAL / "orca-native-check").read_text()
        script = source + '\n' + r'''
native_busybox() {
    case "$*" in
        'stat -c %u /usr/bin/busybox') printf '%s\n' "$OWNER" ;;
        'stat -c %a /usr/bin/busybox') printf '%s\n' "$MODE" ;;
        'stat -c %s /usr/bin/busybox') printf '4096\n' ;;
        'stat -c %Y /usr/bin/busybox') printf '1798761600\n' ;;
        'timeout -s TERM -k 1 2 /bin/busybox true') return "$SUCCESS_STATUS" ;;
        'timeout -s TERM -k 1 1 /bin/busybox sleep 5') return "$TIMEOUT_STATUS" ;;
        *) return 127 ;;
    esac
}
if check_native_tools; then printf 'READY\n'; else printf 'FAILED\n'; fi
'''
        environment = dict(os.environ, OWNER='0', MODE='755', SUCCESS_STATUS='0', TIMEOUT_STATUS='143')
        for changes, expected in (({}, 'READY'), ({'TIMEOUT_STATUS': '124'}, 'READY'),
                                  ({'OWNER': '1000'}, 'FAILED'), ({'MODE': '777'}, 'FAILED'),
                                  ({'SUCCESS_STATUS': '127'}, 'FAILED'),
                                  ({'TIMEOUT_STATUS': '0'}, 'FAILED'),
                                  ({'TIMEOUT_STATUS': '127'}, 'FAILED')):
            with self.subTest(changes=changes):
                result = subprocess.run(['sh', '-eu', '-c', script], env=environment | changes,
                                        capture_output=True, text=True, timeout=3)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout, expected + '\n')

    def test_console_permissions_use_a_profile_owned_device_table(self):
        config = (native.EXTERNAL / "configs/orca_virt_defconfig").read_text().splitlines()
        self.assertIn('BR2_ROOTFS_DEVICE_TABLE="$(BR2_EXTERNAL_ORCA_PATH)/permissions"', config)
        records = [line.split() for line in (native.EXTERNAL / "permissions").read_text().splitlines()
                   if line.strip() and not line.lstrip().startswith("#")]
        self.assertEqual({fields[0] for fields in records},
                         {"/dev", "/tmp", "/etc", "/root", "/etc/passwd", "/etc/shadow"})
        for fields in records:
            with self.subTest(path=fields[0]):
                self.assertEqual(fields[3:5], ["0", "0"])
                self.assertEqual(int(fields[2], 8) & 0o6000, 0)
        modes = {fields[0]: int(fields[2], 8) for fields in records}
        self.assertEqual(modes["/etc/shadow"], 0o600)
        self.assertEqual(modes["/tmp"], 0o1777)

    def test_openrc_and_busybox_overrides_match_the_console_profile(self):
        with tempfile.TemporaryDirectory() as temporary:
            makefile = Path(temporary) / "Makefile"
            makefile.write_text("OPENRC_VERSION = 0.56\n"
                                "OPENRC_POST_INSTALL_TARGET_HOOKS = OPENRC_INSTALL_SYSV_RCS_SCRIPT OPENRC_NO_KBD\n"
                                "BUSYBOX_PERMISSIONS = /bin/busybox f 4755 0 0 - - - - -\n"
                                f"BR2_EXTERNAL_ORCA_PATH = {native.EXTERNAL}\n"
                                f"include {native.EXTERNAL / 'versions.mk'}\n"
                                "$(info version=$(OPENRC_VERSION))\n"
                                "$(info directory=$(OPENRC_PKGDIR))\n"
                                "$(info hooks=$(OPENRC_POST_INSTALL_TARGET_HOOKS))\n"
                                "$(info permissions=$(BUSYBOX_PERMISSIONS))\n"
                                "$(info options=$(OPENRC_CONF_OPTS))\n"
                                "all:\n\t@:\n")
            output = subprocess.check_output(["make", "--no-print-directory", "-f", makefile],
                                             text=True, timeout=10)
            values = dict(line.split("=", 1) for line in output.splitlines())
            self.assertEqual(values["version"], json.loads(native.LOCK.read_text())["openrc"]["version"])
            self.assertEqual(values["directory"], str(native.EXTERNAL / "package/openrc"))
            self.assertIn("OPENRC_NO_KBD", values["hooks"].split())
            self.assertNotIn("OPENRC_INSTALL_SYSV_RCS_SCRIPT", values["hooks"].split())
            permissions = values["permissions"].split()
            self.assertEqual(permissions[:2], ["/bin/busybox", "f"])
            self.assertEqual(int(permissions[2], 8), 0o755)
            options = shlex.split(values["options"])
            self.assertIn("-Dsysvinit=false", options)
            self.assertIn("-Duucp_group=root", options)
            self.assertIn("-Dagetty=[]", options)
            self.assertFalse(any(option.startswith(("-Dos=", "-Dlibrcdir=")) for option in options))

    def test_core_elf_rejects_wrong_abi_and_dependencies(self):
        native.check_core_elf(synthetic_core_elf())
        native.check_core_elf(synthetic_core_elf(needed=("libc.so", "libgcc_s.so.1")))
        cases = {"not-elf": b"x" * 64,
                 "wrong-machine": synthetic_core_elf(machine=62),
                 "not-pie": synthetic_core_elf(elf_type=2),
                 "shared-library": synthetic_core_elf(entry=0),
                 "missing-interpreter": synthetic_core_elf(interpreter=None),
                 "glibc-interpreter": synthetic_core_elf(interpreter="/lib/ld-linux-aarch64.so.1"),
                 "unexpected-dependency": synthetic_core_elf(needed=("libQ.so",)),
                 "additional-dependency": synthetic_core_elf(needed=("libc.so", "libQt6Core.so.6")),
                 "alpine-soname": synthetic_core_elf(needed=("libc.musl-aarch64.so.1",)),
                 "missing-libc": synthetic_core_elf(needed=()),
                 "duplicate-libc": synthetic_core_elf(needed=("libc.so", "libc.so")),
                 "duplicate-libgcc": synthetic_core_elf(needed=("libc.so", "libgcc_s.so.1", "libgcc_s.so.1")),
                 "rpath": synthetic_core_elf(dynamic_path=(15, "/tmp/libraries")),
                 "runpath": synthetic_core_elf(dynamic_path=(29, "/tmp/libraries"))}
        for name, data in cases.items():
            with self.subTest(case=name), self.assertRaises(ValueError):
                native.check_core_elf(data)

    def test_rootfs_accepts_source_musl_and_merged_usr_structure(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            write_native_rootfs(archive, native_rootfs_records())
            native.check_rootfs(archive)

    def test_native_radio_firmware_links_are_exact_and_cannot_escape_the_runtime(self):
        name = 'usr/lib/firmware/qcom/xiaomi/topaz/modem.mdt'
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / 'rootfs.tar'
            records = native_component_records()
            write_native_rootfs(archive, records)
            native.check_rootfs(archive, native_components=True)
            for target in (None, '/private-unit/modem.mdt', '/run/orca/radio-firmware/image/modem.b00'):
                records = native_component_records()
                if target is None:
                    del records[name]
                else:
                    records[name][0].linkname = target
                write_native_rootfs(archive, records)
                with self.subTest(target=target), self.assertRaisesRegex(ValueError, 'radio firmware link'):
                    native.check_rootfs(archive, native_components=True)

    def test_rootfs_checks_rust_support_library_and_transitive_dependencies(self):
        # Structural ELF fixtures are parsed by readelf and never executed.
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for case in ("valid", "missing-libgcc", "wrong-libgcc-architecture",
                         "missing-transitive-library", "wrong-transitive-architecture"):
                records = native_rootfs_records()

                def store(name, data):
                    entry = tarfile.TarInfo(name)
                    entry.size, entry.mode = len(data), 0o755
                    records[name] = entry, data

                store("usr/bin/orca-power", synthetic_core_elf(needed=("libc.so", "libgcc_s.so.1")))
                if case != "missing-libgcc":
                    dependencies = ("libc.so", "libsupport.so") if "transitive" in case else ("libc.so",)
                    store("usr/lib/libgcc_s.so.1", synthetic_core_elf(
                        needed=dependencies, interpreter=None, entry=0,
                        machine=62 if case == "wrong-libgcc-architecture" else 183))
                if case == "wrong-transitive-architecture":
                    store("usr/lib/libsupport.so", synthetic_core_elf(
                        needed=("libc.so",), interpreter=None, entry=0, machine=62))
                write_native_rootfs(archive, records)
                with self.subTest(case=case):
                    if case == "valid":
                        native.check_rootfs(archive)
                    else:
                        with self.assertRaises(ValueError):
                            native.check_rootfs(archive)

    def test_rootfs_requires_init_shell_loader_and_boot_programs(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for name in ("bin", "lib", "sbin", "usr/sbin/init", "usr/bin/sh",
                         "usr/bin/busybox", "usr/bin/stat", "usr/bin/timeout",
                         "usr/sbin/openrc", "usr/sbin/openrc-run",
                         "usr/lib/libc.so", "usr/lib/ld-musl-aarch64.so.1",
                         "usr/libexec/orca/native-ready", "etc/init.d/orca-native-check",
                         "etc/runlevels/default/orca-native-check"):
                records = native_rootfs_records()
                del records[name]
                write_native_rootfs(archive, records)
                with self.subTest(missing=name), self.assertRaises(ValueError):
                    native.check_rootfs(archive)

    def test_rootfs_requires_tools_to_resolve_to_the_verified_busybox(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for name in ("stat", "timeout"):
                records = native_rootfs_records()
                entry = records["usr/bin/" + name][0]
                entry.linkname = "orca-power"
                write_native_rootfs(archive, records)
                with self.subTest(tool=name), self.assertRaisesRegex(ValueError, 'BusyBox applet links'):
                    native.check_rootfs(archive)

    def test_rootfs_requires_merged_usr_aliases(self):
        aliases = (("bin", "bin/sh", "../usr/bin/busybox"),
                   ("sbin", "sbin/init", "../usr/bin/busybox"),
                   ("lib", "lib/ld-musl-aarch64.so.1", "../usr/lib/libc.so"))
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for parent, name, target in aliases:
                records = native_rootfs_records()
                directory = tarfile.TarInfo(parent)
                directory.type, directory.mode = tarfile.DIRTYPE, 0o755
                records[parent] = (directory, None)
                link = tarfile.TarInfo(name)
                link.type, link.mode, link.linkname = tarfile.SYMTYPE, 0o777, target
                records[name] = (link, None)
                write_native_rootfs(archive, records)
                with self.subTest(directory=parent), self.assertRaisesRegex(ValueError, "merged usr"):
                    native.check_rootfs(archive)

    def test_rootfs_rejects_invalid_root_accounts(self):
        cases = (("etc/shadow", b"not-root:*:0:0:99999:7:::\n"),
                 ("etc/shadow", b"root::0:0:99999:7:::\n"),
                 ("etc/shadow", b"root:password:0:0:99999:7:::\n"),
                 ("etc/shadow", b"root:*:0:0:99999:7:::\nroot:*:0:0:99999:7:::\n"),
                 ("etc/passwd", b"not-root:x:0:0:root:/root:/bin/sh\n"),
                 ("etc/passwd", b"root:x:1000:0:root:/root:/bin/sh\n"),
                 ("etc/passwd", b"root:x:0:1000:root:/root:/bin/sh\n"),
                 ("etc/passwd", b"root:x:0:0:root:/root:/bin/sh\nroot:x:0:0:root:/root:/bin/sh\n"))
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for name, content in cases:
                records = native_rootfs_records()
                item, _ = records[name]
                item.size = len(content)
                records[name] = (item, content)
                write_native_rootfs(archive, records)
                with self.subTest(record=name, content=content), self.assertRaises(ValueError):
                    native.check_rootfs(archive)

    def test_rootfs_rejects_empty_or_non_executable_programs(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for name in ("usr/bin/busybox", "usr/bin/orca-power", "usr/sbin/openrc", "usr/sbin/openrc-run"):
                for mutation in ("empty", "not-executable"):
                    records = native_rootfs_records()
                    item, content = records[name]
                    if mutation == "empty":
                        item.size, content = 0, b""
                    else:
                        item.mode = 0o644
                    records[name] = (item, content)
                    write_native_rootfs(archive, records)
                    with self.subTest(program=name, mutation=mutation), self.assertRaises(ValueError):
                        native.check_rootfs(archive)

    def test_rootfs_rejects_wrong_or_unresolvable_runtime_links(self):
        cases = (("usr/sbin/init", "openrc-init"), ("usr/bin/sh", "missing"),
                 ("usr/lib/ld-musl-aarch64.so.1", "libc.musl-aarch64.so.1"),
                 ("etc/runlevels/default/orca-native-check", "/etc/init.d/missing"),
                 ("etc/runlevels/default/orca-native-check", "orca-native-check"))
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for name, target in cases:
                records = native_rootfs_records()
                records[name][0].linkname = target
                write_native_rootfs(archive, records)
                with self.subTest(link=name, target=target), self.assertRaises(ValueError):
                    native.check_rootfs(archive)

    def test_rootfs_rejects_privilege_bits_and_alpine_payload(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for mode in (0o4755, 0o2755):
                records = native_rootfs_records()
                records["usr/bin/busybox"][0].mode = mode
                write_native_rootfs(archive, records)
                with self.subTest(mode=oct(mode)), self.assertRaises(ValueError):
                    native.check_rootfs(archive)
            records = native_rootfs_records()
            item = tarfile.TarInfo("etc/alpine-release")
            item.size = 1
            records[item.name] = (item, b"3")
            write_native_rootfs(archive, records)
            with self.assertRaisesRegex(ValueError, "Alpine"):
                native.check_rootfs(archive)

    def test_rootfs_rejects_non_root_owners_and_non_executable_services(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            for field in ("uid", "gid"):
                records = native_rootfs_records()
                setattr(records["usr/bin/busybox"][0], field, 1000)
                write_native_rootfs(archive, records)
                with self.subTest(field=field), self.assertRaisesRegex(ValueError, "owner"):
                    native.check_rootfs(archive)
            records = native_rootfs_records()
            records["etc/init.d/orca-native-check"][0].mode = 0o644
            write_native_rootfs(archive, records)
            with self.assertRaises(ValueError):
                native.check_rootfs(archive)

    def test_configuration_artifact_verification_detects_changed_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary) / "artifacts"
            report = write_native_fixture(directory)
            self.assertEqual(native.verify(directory), report)
            (directory / "build.log").write_text("Changed after checksum generation.\n")
            with self.assertRaisesRegex(ValueError, "checksum"):
                native.verify(directory)

    def test_artifact_verification_rejects_extra_missing_and_symlink_records(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            for mutation in ("extra", "missing", "symlink"):
                directory = root / mutation
                write_native_fixture(directory)
                if mutation == "extra":
                    (directory / "unexpected").write_text("x")
                else:
                    (directory / "build.log").unlink()
                    if mutation == "symlink":
                        (directory / "build.log").symlink_to("buildroot.config")
                with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                    native.verify(directory)

    def test_artifact_verification_binds_profile_source_recipe_and_status(self):
        cases = (("target", "x86_64-linux-gnu"), ("source_sha256", "0" * 64),
                 ("native_ui", True), ("prebuilt_distribution_packages", True), ("boot", "EMULATOR_TESTED"),
                 ("native_components", False),
                 ("verification", "EMULATOR_TESTED"), ("verification", "COMPILED"),
                 ("recipe", {}))
        with tempfile.TemporaryDirectory() as temporary:
            for index, (field, value) in enumerate(cases):
                directory = Path(temporary) / str(index)
                report = write_native_fixture(directory)
                report[field] = value
                (directory / "manifest.json").write_text(json.dumps(report))
                refresh_native_checksums(directory)
                with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                    native.verify(directory)

    def test_artifact_verification_binds_ci_revision(self):
        with tempfile.TemporaryDirectory() as temporary, patch.dict(
                os.environ, {"GITHUB_ACTIONS": "true", "GITHUB_SHA": "a" * 40}):
            directory = Path(temporary) / "artifacts"
            report = write_native_fixture(directory)
            native.verify(directory)
            report["revision"] = "b" * 40
            (directory / "manifest.json").write_text(json.dumps(report))
            refresh_native_checksums(directory)
            with self.assertRaisesRegex(ValueError, "revision"):
                native.verify(directory)

    def test_empty_or_alpine_archive_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            archive = Path(temporary) / "rootfs.tar"
            with tarfile.open(archive, "x:"):
                pass
            with self.assertRaisesRegex(ValueError, "incomplete"):
                native.check_rootfs(archive)
            with tarfile.open(archive, "w:") as output:
                entry = tarfile.TarInfo("../escape")
                entry.size = 1
                output.addfile(entry, io.BytesIO(b"x"))
            with self.assertRaisesRegex(ValueError, "unsafe"):
                native.check_rootfs(archive)

    def test_core_can_be_built_and_used_without_qt_or_alpine(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary) / "core"
            subprocess.run(["make", "-C", ROOT / "core", "BUILD_DIR=" + str(output)],
                           check=True, capture_output=True, timeout=30)
            self.assertTrue((output / "liborca-core.a").is_file())
            fixture = Path(temporary) / "sysfs"
            fixture.mkdir()
            report = subprocess.check_output([output / "orca-power", "--sysfs", fixture], text=True, timeout=5)
            self.assertIn("state=absent", report)
            self.assertIn("capacity_percent=unknown", report)
            dependencies = subprocess.check_output(["readelf", "-dW", output / "orca-power"], text=True, timeout=5)
            self.assertNotIn("libQt", dependencies)
            self.assertNotIn("libapk", dependencies)

    def test_main_uses_only_the_native_source_workflow(self):
        workflow = (ROOT / ".github/workflows/native-platform.yml").read_text()
        self.assertIn("branches: [main]", workflow)
        self.assertNotIn("rootfs.py build", workflow)
        self.assertFalse((ROOT / "scripts/build/rootfs.py").exists())
        self.assertFalse(any((ROOT / "ui/shell").glob("*.qml")))
