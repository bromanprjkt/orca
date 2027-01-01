"""Boot the verified source-built ORCA console twice in isolated ARM64 VMs."""

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import select
import shutil
import signal
import stat
import subprocess
import sys
import tarfile
import tempfile
import time

import kernel
import native_base

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/boot"))
import qemu_host

LOCK = ROOT / "build/native/boot.json"
SOURCES = [Path(__file__).resolve(), LOCK, Path(qemu_host.__file__), qemu_host.LOCK]
MAXIMUM_LOG = 1024 * 1024
MAXIMUM_RECORD = 256 * 1024
MAXIMUM_ROOTFS = 512 * 1024 * 1024
ANSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def source_digest():
    hashes = {str(path.relative_to(ROOT)): digest(path) for path in SOURCES}
    return hashlib.sha256(json.dumps(hashes, sort_keys=True).encode()).hexdigest()


def configuration():
    config = json.loads(LOCK.read_text())
    require(config["schema"] == 1 and config["machine"] == "virt"
            and config["target"] == "aarch64" and config["cold_boots"] == 2,
            "unsupported native boot profile")
    require(config["target_alpine_packages"] is False and config["guest_network"] is False
            and config["guest_disks"] is False and config["guest_image_modification"] is False,
            "different native VM isolation profile")
    require(config["qemu_host_lock"] == str(qemu_host.LOCK.relative_to(ROOT))
            and digest(qemu_host.LOCK) == config["qemu_host_lock_sha256"],
            "different QEMU host package pins")
    require(0 < config["timeout_seconds"] <= 300 and 0 < config["settle_seconds"] <= 5
            and config["console_maximum_bytes"] == MAXIMUM_LOG, "unsafe native console limits")
    require(config["cpio_generated"]["buildroot_version"]
            == json.loads(native_base.LOCK.read_text())["buildroot"]["version"],
            "different CPIO generator version")
    return config


def arguments(config):
    return ["-machine", "virt,accel=tcg", "-cpu", config["cpu"],
            "-m", str(config["memory_mib"]) + "M", "-smp", str(config["cpus"]),
            "-nodefaults", "-nic", "none", "-display", "none", "-monitor", "none",
            "-serial", "stdio", "-no-reboot", "-rtc", "base=" + config["rtc_base"] + ",clock=vm",
            "-kernel", "Image", "-initrd", "rootfs.cpio.gz", "-append",
            "console=ttyAMA0 rdinit=/sbin/init panic=-1 -- orca_native_test=virt"]


def console_lines(data):
    text = data.decode("utf-8", errors="replace") if isinstance(data, bytes) else data
    text = ANSI.sub("", text).replace("\r", "")
    return [re.sub(r"^\[\s*\d+\.\d+\] ", "", line) for line in text.splitlines()]


def archive_name(name):
    path = PurePosixPath(name)
    require(name and not path.is_absolute() and ".." not in path.parts
            and "\0" not in name, "unsafe native archive name")
    return str(path)


def filesystem_record(mode, uid=0, gid=0, *, data_sha256=None, link=None, major=0, minor=0):
    return {"mode": mode, "uid": uid, "gid": gid, "sha256": data_sha256,
            "link": link, "major": major, "minor": minor}


def tar_inventory(path):
    """Describe target contents without extracting them to the host filesystem."""
    records, links, size = {}, {}, 0
    with tarfile.open(path, "r:") as archive:
        for member in archive:
            size += member.size
            require(0 <= size <= MAXIMUM_ROOTFS, "native tar exceeds size limit")
            name = archive_name(member.name)
            require(name not in records and len(records) < 100000, "duplicate or excessive native tar records")
            if member.isfile() or member.islnk():
                mode = stat.S_IFREG | member.mode
                if member.islnk():
                    links[name] = archive_name(member.linkname)
                    data_sha = None
                else:
                    require(0 <= member.size <= MAXIMUM_ROOTFS, "oversized native tar record")
                    data_sha = hashlib.file_digest(archive.extractfile(member), "sha256").hexdigest()
                record = filesystem_record(mode, member.uid, member.gid, data_sha256=data_sha)
            elif member.issym():
                record = filesystem_record(stat.S_IFLNK | member.mode, member.uid, member.gid, link=member.linkname)
            elif member.isdir():
                record = filesystem_record(stat.S_IFDIR | member.mode, member.uid, member.gid)
            elif member.ischr():
                record = filesystem_record(stat.S_IFCHR | member.mode, member.uid, member.gid,
                                           major=member.devmajor, minor=member.devminor)
            else:
                raise ValueError("unsupported native tar member")
            records[name] = record
    for name in links:
        visited, target = {name}, links[name]
        while target in links:
            require(target not in visited, "native tar hardlink cycle")
            visited.add(target)
            target = links[target]
        require(target in records and stat.S_ISREG(records[target]["mode"])
                and records[target]["sha256"] is not None, "missing native tar hardlink target")
        records[name]["sha256"] = records[target]["sha256"]
    return records


def cpio_inventory(path, maximum=MAXIMUM_ROOTFS):
    records, groups = {}, {}
    consumed = 0
    with gzip.open(path, "rb") as archive:
        def read(count):
            nonlocal consumed
            require(0 <= count <= maximum - consumed, "native CPIO exceeds size limit")
            data = archive.read(count)
            consumed += len(data)
            require(len(data) == count, "truncated native CPIO")
            return data

        while True:
            header = read(110)
            require(header[:6] == b"070701" and re.fullmatch(b"[0-9a-fA-F]{104}", header[6:]),
                    "different native CPIO format")
            values = [int(header[index:index + 8], 16) for index in range(6, 110, 8)]
            inode, mode, uid, gid, nlink, _, size, devmajor, devminor, major, minor, namesize, checksum = values
            require(1 <= namesize <= 4096 and checksum == 0, "invalid native CPIO header")
            raw_name = read(namesize)
            require(raw_name.endswith(b"\0") and b"\0" not in raw_name[:-1], "invalid native CPIO name")
            require(not any(read(-(110 + namesize) % 4)), "nonzero native CPIO name padding")
            name = raw_name[:-1].decode("utf-8", errors="strict")
            if name == "TRAILER!!!":
                require(size == 0, "nonempty native CPIO trailer")
                tail = archive.read(512)
                require(len(tail) <= 511 and not any(tail), "extra native CPIO payload")
                break
            name = archive_name(name)
            require(name not in records and len(records) < 100000, "duplicate or excessive native CPIO records")
            require(stat.S_IFMT(mode) in (stat.S_IFREG, stat.S_IFDIR, stat.S_IFLNK, stat.S_IFCHR)
                    and not mode & ~0o177777 and nlink > 0, "unsupported native CPIO member")
            if stat.S_ISREG(mode):
                hasher = hashlib.sha256()
                remaining = size
                while remaining:
                    chunk = read(min(1024 * 1024, remaining))
                    hasher.update(chunk)
                    remaining -= len(chunk)
                record = filesystem_record(mode, uid, gid, data_sha256=hasher.hexdigest())
                if nlink > 1:
                    groups.setdefault((devmajor, devminor, inode), []).append((name, size))
            elif stat.S_ISLNK(mode):
                require(size <= 4095, "oversized native CPIO symlink")
                target = read(size).decode("utf-8", errors="strict")
                require(target and "\0" not in target, "invalid native CPIO symlink")
                record = filesystem_record(mode, uid, gid, link=target)
            else:
                require(size == 0, "unexpected native CPIO member data")
                record = filesystem_record(mode, uid, gid, major=major, minor=minor)
            require(not any(read(-size % 4)), "nonzero native CPIO data padding")
            records[name] = record
    for members in groups.values():
        hashes = {records[name]["sha256"] for name, size in members if size}
        require(len(hashes) <= 1, "conflicting native CPIO hardlink data")
        content = next(iter(hashes), hashlib.sha256(b"").hexdigest())
        metadata = {tuple((key, value) for key, value in records[name].items() if key != "sha256")
                    for name, _ in members}
        require(len(metadata) == 1, "conflicting native CPIO hardlink metadata")
        for name, _ in members:
            records[name]["sha256"] = content
    return records


def check_initramfs(tar_path, cpio_path, config):
    expected = tar_inventory(tar_path)
    actual = cpio_inventory(cpio_path)
    generated = config["cpio_generated"]
    init = filesystem_record(stat.S_IFREG | generated["init_mode"],
                             data_sha256=generated["init_sha256"])
    console = filesystem_record(stat.S_IFCHR | generated["console_mode"], major=5, minor=1)
    require(actual.get("init") == init and actual.get("dev/console") == console,
            "different Buildroot CPIO bootstrap")
    expected.setdefault("init", init)
    expected.setdefault("dev/console", console)
    require(expected == actual, "native tar and CPIO contents differ")
    return len(actual)


def check_console(data, release, graphical=False):
    lines = console_lines(data)
    require(len(data) <= MAXIMUM_LOG, "native console exceeds limit")
    text = "\n".join(lines)
    for failure in ("Kernel panic", "Oops:", "BUG:", "segfault", "ERROR:",
                    "ORCA_NATIVE_DEFAULT_FAILED", "ORCA_NATIVE_CORE_FAILED",
                    "Attempted to kill init", "No working init found"):
        require(failure not in text, "native guest failure: " + failure)
    require(not re.search(r"\[\s*!!\s*\]", text), "failed native OpenRC service")
    boots = [line for line in lines if line.startswith("Linux version ")]
    require(len(boots) == 1 and boots[0].startswith("Linux version " + release + " "),
            "different or repeated native kernel boot")
    init = "Run /sbin/init as init process"
    require(lines.count(init) == 1, "missing native PID 1 execution")
    core = "ORCA_NATIVE_CORE_READY kernel=" + release
    default = "ORCA_NATIVE_DEFAULT_READY kernel=" + release
    events = [line for line in lines if line.startswith("ORCA_NATIVE_")]
    if graphical:
        require(not any("_FAILED" in line for line in events), "failed native UI experiment")
        readiness = [line for line in events if line.startswith(("ORCA_NATIVE_CORE_", "ORCA_NATIVE_DEFAULT_"))]
        require(events[:2] == readiness, "native UI preceded OpenRC readiness")
        events = readiness
    require(events == [core, default], "incomplete or different native OpenRC readiness")
    require(lines.index(boots[0]) < lines.index(init) < lines.index(core) < lines.index(default),
            "wrong native boot order")
    return {"kernel_boots": 1, "pid1": "BusyBox", "runlevel": "default",
            "core_executable": "orca-power", "native_ui": False}


def ready(data, release):
    expected = "ORCA_NATIVE_DEFAULT_READY kernel=" + release
    # Only complete newline-terminated records can end a boot. A partial record
    # at a pipe boundary is left for the next read.
    complete = data[:data.rfind(b"\n") + 1]
    return expected in console_lines(complete)


def run_console(command, work, log_path, release, *, timeout=240, settle=1, maximum=MAXIMUM_LOG):
    """Supervise one VM and retain bounded console bytes on every outcome."""
    require(0 < timeout <= 300 and 0 < settle <= 5 and 0 < maximum <= MAXIMUM_LOG,
            "invalid VM capture limits")
    deadline = time.monotonic() + timeout
    success_at = None
    console = bytearray()
    with log_path.open("xb") as log, subprocess.Popen(
            command, cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, start_new_session=True) as vm:
        def retain(data):
            retained = data[:maximum - len(console)]
            console.extend(retained)
            log.write(retained)
            log.flush()
            require(len(retained) == len(data), "native console exceeds limit")

        def drain():
            while select.select([vm.stdout], [], [], 0)[0]:
                data = os.read(vm.stdout.fileno(), min(16384, maximum + 1 - len(console)))
                if not data:
                    break
                retain(data)

        try:
            while True:
                now = time.monotonic()
                if vm.poll() is not None:
                    drain()
                    raise ValueError("QEMU exited before the host stopped a ready VM")
                if success_at is not None and now >= success_at + settle:
                    break
                if now >= deadline:
                    raise TimeoutError("native QEMU readiness timed out")
                wait = min(deadline - now, success_at + settle - now if success_at is not None else 1)
                if not select.select([vm.stdout], [], [], wait)[0]:
                    continue
                data = os.read(vm.stdout.fileno(), min(16384, maximum + 1 - len(console)))
                require(data, "QEMU console closed before the host stopped a ready VM")
                retain(data)
                if success_at is None and ready(bytes(console), release):
                    check_console(bytes(console), release)
                    success_at = time.monotonic()
            result = check_console(bytes(console), release)
            # This deliberately checks cold boot readiness only. A host signal
            # terminates the diskless VM and does not prove guest shutdown.
            os.killpg(vm.pid, signal.SIGTERM)
            try:
                returncode = vm.wait(timeout=5)
                stop = "host-sigterm"
            except subprocess.TimeoutExpired:
                os.killpg(vm.pid, signal.SIGKILL)
                returncode = vm.wait(timeout=5)
                stop = "host-sigkill-after-timeout"
            require(returncode in (0, 1, -signal.SIGTERM, 128 + signal.SIGTERM, -signal.SIGKILL),
                    "unexpected QEMU exit after host stop")
            drain()
            check_console(bytes(console), release)
            return result | {"host_stop": stop, "qemu_exit_code": returncode,
                             "console_bytes": len(console)}
        finally:
            if vm.poll() is None:
                try:
                    os.killpg(vm.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                vm.wait(timeout=5)
            try:
                drain()
            except ValueError:
                # An over-limit guest cannot enlarge the persisted bounded log.
                pass


def checked_inputs(base_directory, kernel_directory):
    base = native_base.verify(base_directory)
    require(base["verification"] == "COMPILED", "native boot needs compiled source userspace")
    image = kernel.verify(kernel_directory, "virt", image=True)
    revision = base["revision"]
    require(isinstance(revision, str) and re.fullmatch(r"[0-9a-f]{40}", revision)
            and image["revision"] == revision, "different native kernel and userspace revisions")
    require(base["recipe"]["linux_headers"]["version"] == image["kernel"]["version"]
            and base["recipe"]["linux_headers"]["sha256"] == image["kernel"]["sha256"],
            "different native UAPI source")
    count = check_initramfs(base_directory / "rootfs.tar", base_directory / "rootfs.cpio.gz", configuration())
    return {"revision": revision, "base_build_id": base["build_id"],
            "base_source_sha256": base["source_sha256"],
            "base_manifest_sha256": digest(base_directory / "manifest.json"),
            "rootfs_sha256": digest(base_directory / "rootfs.tar"),
            "initramfs_sha256": digest(base_directory / "rootfs.cpio.gz"),
            "filesystem_records": count,
            "kernel_build_id": image["build_id"], "kernel_source_sha256": image["source_sha256"],
            "image_sha256": digest(kernel_directory / "Image"),
            "kernel_manifest_sha256": digest(kernel_directory / "manifest.json"),
            "release": image["release"]}


def checksums(output):
    return "".join(f"{digest(path)}  {path.name}\n" for path in sorted(output.iterdir())
                   if path.name != "SHA256SUMS")


def verify(base_directory, kernel_directory, output):
    config = configuration()
    inputs = checked_inputs(base_directory, kernel_directory)
    names = {"manifest.json", "SHA256SUMS", "console-1.log", "console-2.log"}
    require(output.is_dir() and not output.is_symlink()
            and {path.name for path in output.iterdir()} == names, "different native boot artifact set")
    for path in output.iterdir():
        maximum = MAXIMUM_LOG if path.name.startswith("console-") else MAXIMUM_RECORD
        require(path.is_file() and not path.is_symlink() and 0 < path.stat().st_size <= maximum,
                "unsafe native boot artifact")
    require((output / "SHA256SUMS").read_text() == checksums(output), "native boot checksum mismatch")
    report = json.loads((output / "manifest.json").read_text())
    require(report["project"] == "ORCA" and report["target"] == "aarch64"
            and report["machine"] == "virt" and report["verification"] == "EMULATOR_TESTED"
            and report["device"] == "NOT_TESTED" and report["native_ui"] is False,
            "incorrect native boot status")
    require(report["source_sha256"] == source_digest() and report["profile"] == config
            and report["inputs"] == inputs and report["args"] == arguments(config),
            "different native boot sources or inputs")
    qemu = report["qemu"]
    pins = json.loads(qemu_host.LOCK.read_text())
    version = pins["qemu-system-aarch64"]["version"].split("-r")[0]
    require(qemu["origin"] == config["qemu_host_origin"] and qemu["package_pins"] == pins
            and qemu["version"].split()[:4] == ["QEMU", "emulator", "version", version]
            and qemu["binary_sha256"] == config["qemu_binary_sha256"], "different QEMU host evidence")
    require(len(report["boots"]) == 2, "native boot count differs")
    for index, boot in enumerate(report["boots"], 1):
        log = (output / f"console-{index}.log").read_bytes()
        require(boot["checks"] == check_console(log, inputs["release"])
                and boot["console_bytes"] == len(log) and boot["number"] == index
                and boot["host_stop"] in ("host-sigterm", "host-sigkill-after-timeout")
                and boot["qemu_exit_code"] in (0, 1, -signal.SIGTERM, 128 + signal.SIGTERM, -signal.SIGKILL),
                "different cold boot evidence")
    return report


def run(base_directory, kernel_directory, output, cache=None):
    require(os.geteuid() != 0 and not output.exists(), "use a new output directory as a regular user")
    config = configuration()
    inputs = checked_inputs(base_directory, kernel_directory)
    source = source_digest()
    output.mkdir(parents=True)
    stage = "prepare QEMU host tools"
    try:
        with tempfile.TemporaryDirectory(prefix="orca-native-boot-") as temporary:
            work = Path(temporary)
            command, version = qemu_host.prepare(work, cache)
            qemu = {"origin": config["qemu_host_origin"], "version": version,
                    "binary_sha256": digest(Path(command[-1])),
                    "package_pins": json.loads(qemu_host.LOCK.read_text())}
            require(qemu["binary_sha256"] == config["qemu_binary_sha256"], "different QEMU host binary")
            shutil.copyfile(kernel_directory / "Image", work / "Image")
            shutil.copyfile(base_directory / "rootfs.cpio.gz", work / "rootfs.cpio.gz")
            require(digest(work / "Image") == inputs["image_sha256"]
                    and digest(work / "rootfs.cpio.gz") == inputs["initramfs_sha256"],
                    "native VM inputs changed during copying")
            boots = []
            for number in range(1, 3):
                stage = f"cold boot {number}"
                print(f"Testing native ARM64 console, cold boot {number}/2", flush=True)
                result = run_console(command + arguments(config), work, output / f"console-{number}.log",
                                     inputs["release"], timeout=config["timeout_seconds"],
                                     settle=config["settle_seconds"], maximum=config["console_maximum_bytes"])
                checks = {name: result.pop(name) for name in ("kernel_boots", "pid1", "runlevel",
                                                             "core_executable", "native_ui")}
                boots.append(result | {"number": number, "checks": checks})
            require(source_digest() == source and checked_inputs(base_directory, kernel_directory) == inputs,
                    "native boot sources or inputs changed during execution")
            report = {"project": "ORCA", "target": "aarch64", "machine": "virt",
                      "verification": "EMULATOR_TESTED", "device": "NOT_TESTED", "native_ui": False,
                      "source_sha256": source, "inputs": inputs, "profile": config,
                      "args": arguments(config), "qemu": qemu, "boots": boots}
            (output / "manifest.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
            (output / "SHA256SUMS").write_text(checksums(output))
        verify(base_directory, kernel_directory, output)
    except BaseException as error:
        (output / "failure.json").write_text(json.dumps(
            {"verification": "FAILED", "stage": stage, "type": type(error).__name__,
             "message": str(error)[:1000], "inputs": inputs}, indent=2, sort_keys=True) + "\n")
        raise
    print("Two native ARM64 cold boots passed. Guest shutdown, UI and Topaz remain untested.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("kernel", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--qemu-cache", type=Path)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.verify:
        verify(args.base, args.kernel, args.output)
        print("Native cold boot artifacts verified. Topaz and UI remain untested.")
    else:
        run(args.base, args.kernel, args.output, args.qemu_cache)
