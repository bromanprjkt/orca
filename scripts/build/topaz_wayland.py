"""Install the signed Firefox runtime used by the embedded Topaz Wayland server."""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

from alpine_sysroot import require
from arm64_probe import ROOT
import kernel
import rootfs
import topaz_mobile

LOCK = ROOT / "build/qt/topaz-wayland.json"
PHONE = ROOT / "build/qt/phone.json"
SOURCES = [Path(__file__).resolve(), Path(kernel.__file__), LOCK, PHONE]
APK_LIMIT = 256 * 1024 ** 2
RECORD = "usr/share/orca/wayland-packages.json"
FILES = ("usr/bin/firefox", "usr/lib/firefox/firefox", "usr/lib/firefox/libxul.so", "usr/lib/firefox/omni.ja",
         "usr/share/fonts/TTF/DejaVuSans.ttf", "usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
         "opt/orca/lib/libQt6WaylandCompositor.so.6",
         "opt/orca/lib/qt6/qml/QtWayland/Compositor/qmldir",
         "opt/orca/lib/qt6/qml/QtWayland/Compositor/XdgShell/qmldir")
FONTS = ("DejaVuSans.ttf", "DejaVuSans-Bold.ttf")


def check_firefox_version(text):
    version = specification()["packages"]["firefox"]["version"].rsplit("-r", 1)[0]
    require(re.search(r"(?m)^Mozilla Firefox " + re.escape(version) + r"$", text),
            "Firefox executable version does not match the package lock")


def specification():
    spec = json.loads(LOCK.read_text())
    require(spec["target"] == "aarch64-linux-musl" and spec["world"] == ["firefox"],
            "unexpected Topaz Wayland profile")
    existing = json.loads(rootfs.LOCK.read_text())["packages"] | topaz_mobile.specification()["packages"]
    require(not spec["packages"].keys() & existing.keys(), "Wayland layer overlaps installed packages")
    for name, item in spec["packages"].items():
        require(item["repo"] in ("main", "community") and item["license"]
                and re.fullmatch(r"[0-9a-f]{40}", item["aports_commit"])
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                and re.fullmatch(r"[a-zA-Z0-9.+_~-]+", name + "-" + item["version"]),
                "invalid Wayland package lock")
    phone = json.loads(PHONE.read_text())["packages"]
    require(all(phone["firefox"][key] == spec["packages"]["firefox"][key]
                for key in ("version", "sha256", "aports_commit", "license", "repo")),
            "different Firefox pins")
    require(all(phone["sqlite-libs"][key] == existing["sqlite-libs"][key]
                for key in ("version", "sha256", "aports_commit")), "different SQLite pins")
    return spec


def packages():
    return (json.loads(rootfs.LOCK.read_text())["packages"]
            | topaz_mobile.specification()["packages"] | specification()["packages"])


def check_database(data):
    expected = packages()
    found = {}
    for record in data.strip().split("\n\n"):
        fields = dict(line.split(":", 1) for line in record.splitlines() if line[:2] in ("P:", "V:", "A:", "c:", "L:"))
        name = fields.get("P")
        require(name in expected and name not in found, "unexpected Wayland installed package")
        require(fields.get("A") in ("aarch64", "noarch")
                and all(fields.get(key) == expected[name][field] for key, field in
                        (("V", "version"), ("c", "aports_commit"), ("L", "license"))),
                f"different installed package {name}")
        found[name] = fields["V"]
    require(found.keys() == expected.keys(), "incomplete Wayland package closure")
    return found


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def layout_record(tree):
    installed = check_database((tree / "lib/apk/db/installed").read_text())
    files = {}
    for name in FILES:
        path = tree / name
        require(path.is_file() and not path.is_symlink() and path.resolve().is_relative_to(tree.resolve()),
                f"missing Wayland runtime {name}")
        files[name] = dict(sha256=digest(path), bytes=path.stat().st_size, mode=oct(path.stat().st_mode & 0o777))
    for name in FONTS:
        original = tree / "opt/orca/fonts" / name
        require(original.is_file() and not original.is_symlink()
                and digest(original) == files["usr/share/fonts/TTF/" + name]["sha256"],
                "system font differs from the pinned Qt runtime")
    firefox = tree / "usr/bin/firefox"
    require(firefox.is_file() and not firefox.is_symlink() and os.access(firefox, os.X_OK)
            and firefox.read_text() == '#!/bin/sh\nexec /usr/lib/firefox/firefox "$@"\n',
            "missing Firefox launcher")
    return dict(format=1, packages=installed, files=files, sandbox="Firefox default", device="NOT_TESTED")


def verify_layout(tree):
    actual = layout_record(tree)
    require(json.loads((tree / RECORD).read_text()) == actual, "different Wayland payload record")
    return actual


def verify_ext4(image, tool):
    record = json.loads(tool("debugfs", "-R", "cat /" + RECORD, image))
    expected = {name: item["version"] for name, item in packages().items()}
    require(record.keys() == {"format", "packages", "files", "sandbox", "device"}
            and record["format"] == 1 and record["packages"] == expected
            and record["sandbox"] == "Firefox default" and record["device"] == "NOT_TESTED"
            and set(record["files"]) == set(FILES), "different Wayland image package record")
    check_database(tool("debugfs", "-R", "cat /lib/apk/db/installed", image))
    with tempfile.TemporaryDirectory(prefix="orca-wayland-ext4-") as temporary:
        for name, meta in record["files"].items():
            require(meta.keys() == {"sha256", "bytes", "mode"}
                    and re.fullmatch(r"[0-9a-f]{64}", meta["sha256"])
                    and isinstance(meta["bytes"], int) and 0 < meta["bytes"] < 512 * 1024 ** 2
                    and meta["mode"] in ("0o644", "0o755"), "invalid Wayland file record")
            status = tool("debugfs", "-R", "stat /" + name, image)
            require(re.search(r"Type:\s+regular\s+Mode:\s+0*" + format(int(meta["mode"], 8), "o") + r"\b", status)
                    and re.search(r"User:\s+0\s+Group:\s+0\b", status),
                    f"wrong Wayland image metadata {name}")
            target = Path(temporary) / "payload"
            tool("debugfs", "-R", f"dump /{name} {target}", image)
            require(target.is_file() and target.stat().st_size == meta["bytes"]
                    and digest(target) == meta["sha256"], f"corrupt Wayland image file {name}")
            target.unlink()
    return record


def install(work, tree):
    spec = specification()
    base = json.loads(rootfs.LOCK.read_text())
    source = os.environ.get("ORCA_WAYLAND_INPUTS")
    offline = Path(source) if source else None
    work.mkdir()
    apk, qemu, _ = rootfs.acquire(work, dict(base, packages={}), offline)

    def download(name):
        item = spec["packages"][name]
        filename = f"{name}-{item['version']}.apk"
        url = base["repository"].replace("/main/", f"/{item['repo']}/") + filename
        path = work / filename
        if offline:
            cached = offline / filename
            require(cached.is_file() and not cached.is_symlink() and 0 < cached.stat().st_size <= APK_LIMIT
                    and digest(cached) == item["sha256"], f"unrecognized Wayland input {name}")
            with cached.open("rb") as source, path.open("xb") as output:
                shutil.copyfileobj(source, output)
        else:
            kernel.download(dict(item, url=url), path, maximum=APK_LIMIT)
        require(0 < path.stat().st_size <= APK_LIMIT and digest(path) == item["sha256"],
                f"unrecognized Wayland input {name}")
        return path

    with ThreadPoolExecutor(max_workers=4) as pool:
        inputs = list(pool.map(download, sorted(spec["packages"])))
    args = [apk, "--no-network", "--keys-dir", work / "aarch64"]
    rootfs.run(*args, "verify", *inputs)
    args += ["--root", tree, "--arch", "aarch64", "--no-cache", "--no-logfile",
             "--usermode", "--no-scripts", "--repositories-file", "/dev/null"]
    rootfs.run(*args, "add", *inputs)
    world = base["world"] + topaz_mobile.specification()["world"] + spec["world"]
    (tree / "etc/apk/world").write_text("".join(name + "\n" for name in world))
    rootfs.run(*args, "add", "--simulate", *world)
    fonts = tree / "usr/share/fonts/TTF"
    fonts.mkdir(parents=True, exist_ok=True)
    for name in FONTS:
        source, destination = tree / "opt/orca/fonts" / name, fonts / name
        require(source.is_file() and not source.is_symlink()
                and not destination.exists() and not destination.is_symlink(), "invalid system font source or destination")
        with source.open("rb") as original, destination.open("xb") as output:
            shutil.copyfileobj(original, output)
        destination.chmod(0o644)
    for name in ("usr/lib/firefox/firefox", "usr/lib/firefox/libxul.so"):
        rootfs.run(qemu, "-L", tree, tree / "lib/ld-musl-aarch64.so.1", "--library-path",
                   f"{tree}/lib:{tree}/usr/lib:{tree}/usr/lib/firefox", "--list", tree / name)
    version = rootfs.run(qemu, "-L", tree, "-E",
                         f"LD_LIBRARY_PATH={tree}/lib:{tree}/usr/lib:{tree}/usr/lib/firefox",
                         tree / "usr/lib/firefox/firefox", "--version")
    check_firefox_version(version)
    print("Firefox ARM64 version matches the signed package lock", flush=True)
    record = layout_record(tree)
    target = tree / RECORD
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n")
    target.chmod(0o644)
    verify_layout(tree)
