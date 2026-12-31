"""Install signed system services and time zones into the Topaz graphical filesystem."""

from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import shutil

from alpine_sysroot import fetch, require, sha256
from arm64_probe import ROOT
import rootfs

LOCK = ROOT / "build/rootfs/topaz-mobile.json"
RUNTIME = ROOT / "system/userdebug"
RULE = RUNTIME / "10-orca.rules"
DEVICE_RULES = RUNTIME / "99-orca-controls.rules"
INIT_SCRIPTS = (RUNTIME / "orca-fprintd", RUNTIME / "orca-wifi", RUNTIME / "orca-ntpd")
SOURCES = [Path(__file__).resolve(), LOCK, RULE, DEVICE_RULES, *INIT_SCRIPTS]
SERVICES = {"sysinit": ("udev", "udev-trigger"), "boot": ("swclock", "dbus", "polkit"),
            "default": ("orca-wifi", "modemmanager", "networkmanager", "bluetooth", "orca-fprintd", "orca-ntpd")}
ACCOUNTS = {"messagebus": 80, "polkitd": 102, "ntp": 123, "orca": 1000}
BINARIES = ("usr/bin/dbus-daemon", "usr/lib/polkit-1/polkitd", "usr/sbin/NetworkManager",
            "usr/sbin/ModemManager", "usr/lib/bluetooth/bluetoothd", "sbin/wpa_supplicant",
            "usr/libexec/fprintd", "sbin/udevd")


def specification():
    spec = json.loads(LOCK.read_text())
    require(set(spec["world"]) <= spec["packages"].keys(), "missing mobile package")
    for name, meta in spec["packages"].items():
        require(meta["repo"] in ("main", "community") and meta["license"]
                and re.fullmatch(r"[0-9a-f]{40}", meta["aports_commit"])
                and re.fullmatch(r"[0-9a-f]{64}", meta["sha256"])
                and re.fullmatch(r"[a-zA-Z0-9.+_~-]+", name + "-" + meta["version"]), "invalid mobile package")
    return spec


def configure(tree):
    # apk runs without maintainer scripts. Allocate only locked service accounts.
    for account, uid in ACCOUNTS.items():
        home = "/home/orca" if account == "orca" else "/var/empty"
        for name, line in (("passwd", f"{account}:x:{uid}:{uid}:{account}:{home}:/sbin/nologin"),
                           ("group", f"{account}:x:{uid}:"), ("shadow", f"{account}:!:::::::")):
            file = tree / "etc" / name
            entries = [entry.split(":") for entry in file.read_text().splitlines()]
            existing = [fields for fields in entries if fields[0] == account]
            if account == "ntp" and existing:
                require(len(existing) == 1, f"duplicate {name} account ntp")
                fields = existing[0]
                if name == "shadow":
                    require(fields[1] in ("!", "*"), "unlocked ntp account")
                else:
                    require(fields[2] == str(uid) and
                            sum(entry[2] == str(uid) for entry in entries) == 1,
                            f"conflicting {name} account ntp")
                    if name == "passwd":
                        require(fields[3] == str(uid) and fields[5:] == [home, "/sbin/nologin"],
                                "unexpected ntp privileges")
                continue
            for entry in file.read_text().splitlines():
                fields = entry.split(":")
                require(fields[0] != account and (name == "shadow" or fields[2] != str(uid)),
                        f"conflicting {name} account {account}")
            with file.open("a") as output:
                output.write(line + "\n")
    rule = tree / "etc/polkit-1/rules.d" / RULE.name
    shutil.copyfile(RULE, rule)
    rule.chmod(0o644)
    rule = tree / "etc/udev/rules.d" / DEVICE_RULES.name
    rule.parent.mkdir(mode=0o755, parents=True, exist_ok=True)
    shutil.copyfile(DEVICE_RULES, rule)
    rule.chmod(0o644)
    for script in INIT_SCRIPTS:
        service = tree / "etc/init.d" / script.name
        shutil.copyfile(script, service)
        service.chmod(0o755)
    for level, names in SERVICES.items():
        for name in names:
            require((tree / "etc/init.d" / name).is_file(), f"missing service {name}")
            (tree / "etc/runlevels" / level / name).symlink_to("../../init.d/" + name)
    (tree / "etc/NetworkManager/conf.d/10-orca.conf").write_text(
        "[main]\nauth-polkit=true\ndhcp=internal\n[connectivity]\nenabled=false\n")
    # No factory ID, radio credentials, or authentication templates in a build.
    require(not (tree / "etc/machine-id").exists(), "unexpected machine identity")
    (tree / "etc/localtime").symlink_to("../usr/share/zoneinfo/UTC")
    # swclock preserves time without rewriting the Android PMIC counter.
    clock = tree / "var/lib/misc/openrc-shutdowntime"
    clock.parent.mkdir(parents=True, exist_ok=True)
    require(not clock.exists() and not clock.is_symlink(), "unexpected saved clock")
    clock.touch(mode=0o600)
    # A fresh image has only a release-date lower bound until NTP succeeds.
    os.utime(clock, (1798675200, 1798675200))


def install(work, tree):
    spec = specification()
    base = json.loads(rootfs.LOCK.read_text())
    require(not base["packages"].keys() & spec["packages"].keys(), "mobile layer overlaps base")
    cache = os.environ.get("ORCA_MOBILE_INPUTS")
    offline = Path(cache) if cache else None
    work.mkdir()
    apk, qemu, _ = rootfs.acquire(work, dict(base, packages={}), offline)

    def download(name):
        item = spec["packages"][name]
        filename = f"{name}-{item['version']}.apk"
        url = base["repository"].replace("/main/", f"/{item['repo']}/") + filename
        data = (offline / filename).read_bytes() if offline else fetch(dict(item, url=url))
        require(sha256(data) == item["sha256"], f"unrecognized mobile input {name}")
        path = work / filename
        path.write_bytes(data)
        return path

    with ThreadPoolExecutor(max_workers=4) as pool:
        packages = list(pool.map(download, sorted(spec["packages"])))
    args = [apk, "--no-network", "--keys-dir", work / "aarch64"]
    rootfs.run(*args, "verify", *packages)
    args += ["--root", tree, "--arch", "aarch64", "--no-cache", "--no-logfile", "--usermode",
             "--no-scripts", "--repositories-file", "/dev/null"]
    rootfs.run(*args, "add", *packages)
    world = base["world"] + spec["world"]
    (tree / "etc/apk/world").write_text("".join(name + "\n" for name in world))
    rootfs.run(*args, "add", "--simulate", *world)
    installed = rootfs.run(qemu, "-L", tree, "-E", "LD_LIBRARY_PATH=/usr/lib:/lib",
                           tree / "sbin/apk", "--root", tree, "--no-network", "--no-cache", "info")
    require(set(installed.splitlines()) == spec["packages"].keys() | base["packages"].keys(), "mobile apk mismatch")
    for binary in BINARIES:
        rootfs.run(qemu, "-L", tree, tree / "lib/ld-musl-aarch64.so.1", "--library-path", f"{tree}/lib:{tree}/usr/lib",
                   "--list", tree / binary)
    configure(tree)
