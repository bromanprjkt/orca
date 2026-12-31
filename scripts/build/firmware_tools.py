"""Select signed Alpine ELF tools for read-only access to device firmware."""

from concurrent.futures import ThreadPoolExecutor
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import tarfile
import tempfile

from alpine_sysroot import fetch, require, sha256, verified_payload
from arm64_probe import ROOT
import rootfs

LOCK = ROOT / "build/firmware/filesystem-tools.json"
TABLE = ROOT / "system/userdebug/vendor-table.awk"
SPEC = json.loads(LOCK.read_text())
PREFIX = "opt/orca/firmware-tools"
LICENSES = {name: ROOT / "LICENSES/firmware-tools" / name for name in SPEC["notices"]}
SOURCES = [Path(__file__).resolve(), LOCK, TABLE, *LICENSES.values()]


def specification():
    require(SPEC["loader"] == "/lib/ld-musl-aarch64.so.1", "unexpected tool loader")
    require(2 <= len(SPEC["files"]) <= 128 and len(SPEC["packages"]) <= 100, "tool bundle budget exceeded")
    require({name for name in SPEC["files"] if name.startswith("bin/")} ==
            {"bin/lpdump", "bin/dmsetup"}, "unexpected firmware executable")
    require(sum(item["bytes"] for item in SPEC["files"].values()) < 32 * 1024 ** 2, "tool bundle too large")
    for name, item in SPEC["packages"].items():
        require(re.fullmatch(r"[A-Za-z0-9_.+~-]+", name + "-" + item["version"])
                and item["repo"] in ("main", "community") and item["license"]
                and re.fullmatch(r"[0-9a-f]{40}", item["aports_commit"])
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"]), "invalid tool package")
    for name, item in SPEC["files"].items():
        require(re.fullmatch(r"(?:bin/[a-z]+|lib/[A-Za-z0-9_.+-]+)", name)
                and item["package"] in SPEC["packages"] and item["bytes"] > 64
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                and item["mode"] == ("0700" if name.startswith("bin/") else "0644"), "invalid tool file")
        source = PurePosixPath(item["source"])
        require(not source.is_absolute() and ".." not in source.parts, "invalid tool archive path")
    for name, path in LICENSES.items():
        require(re.fullmatch(r"[A-Za-z0-9_.+-]+\.txt", name) and
                sha256(path.read_bytes()) == SPEC["notices"][name]["sha256"], "firmware tool license changed")
    return SPEC


def notice():
    lines = ["ORCA device firmware filesystem tools",
             "Selected unmodified ELF files from Alpine v3.25 ARM64 packages.",
             "No Android services, ADB, package scripts or Python runtime are included.",
             SPEC["license_note"],
             "Package, version, SPDX license and immutable packaging source follow.", ""]
    for name, item in sorted(SPEC["packages"].items()):
        source = ("https://gitlab.alpinelinux.org/alpine/aports/-/tree/" + item["aports_commit"] +
                  "/" + item["repo"] + "/" + item["origin"])
        lines.append("\t".join((name, item["version"], item["license"], source)))
    return ("\n".join(lines) + "\n").encode()


def install(tree):
    spec = specification()
    base = json.loads(rootfs.LOCK.read_text())
    cache = os.environ.get("ORCA_FIRMWARE_TOOL_INPUTS")
    with tempfile.TemporaryDirectory(prefix="orca-firmware-tools-") as tmp:
        work = Path(tmp)
        key_spec = base["keys"]["aarch64"]
        key = work / Path(key_spec["url"]).name
        key.write_bytes(fetch(key_spec))

        def acquire(name):
            item = spec["packages"][name]
            filename = name + "-" + item["version"] + ".apk"
            url = base["repository"].replace("/main/", "/" + item["repo"] + "/") + filename
            data = (Path(cache) / filename).read_bytes() if cache else fetch(dict(item, url=url))
            require(sha256(data) == item["sha256"], "firmware tool APK checksum mismatch")
            return name, data

        with ThreadPoolExecutor(max_workers=4) as pool:
            packages = dict(pool.map(acquire, sorted(spec["packages"])))
        payloads = {name: verified_payload(data, name, spec["packages"][name], key)
                    for name, data in packages.items()}
        dest = tree / PREFIX
        dest.mkdir(mode=0o700, parents=True)
        for directory in ("bin", "lib"):
            (dest / directory).mkdir(mode=0o700)
        for name, item in spec["files"].items():
            with tarfile.open(fileobj=io.BytesIO(payloads[item["package"]]), mode="r:gz") as archive:
                member = archive.getmember(item["source"])
                require(member.isfile() and member.size == item["bytes"], "unexpected tool archive member")
                data = archive.extractfile(member).read()
            require(sha256(data) == item["sha256"] and data[:6] == b"\x7fELF\x02\x01"
                    and int.from_bytes(data[18:20], "little") == 183, "unexpected ARM64 tool ELF")
            path = dest / name
            with path.open("xb") as output:
                output.write(data)
            path.chmod(int(item["mode"], 8))
            dynamic = subprocess.check_output(["readelf", "-d", path], text=True)
            paths = [list(item) for item in re.findall(r"\((RPATH|RUNPATH)\).*?\[([^]]*)\]", dynamic)]
            require(paths == item["library_search_paths"] and
                    all(kind == "RUNPATH" and path == "$ORIGIN" for kind, path in paths),
                    "unexpected firmware tool library path")
            dependencies = re.findall(r"\(NEEDED\).*?\[([^]]+)\]", dynamic)
            require(all("lib/" + lib in spec["files"] or lib == "libc.musl-aarch64.so.1"
                        for lib in dependencies), "incomplete firmware tool libraries")
        (dest / "NOTICE").write_bytes(notice())
        (dest / "NOTICE").chmod(0o644)
        (dest / TABLE.name).write_bytes(TABLE.read_bytes())
        (dest / TABLE.name).chmod(0o600)
        (dest / "licenses").mkdir(mode=0o700)
        for name, path in LICENSES.items():
            (dest / "licenses" / name).write_bytes(path.read_bytes())
            (dest / "licenses" / name).chmod(0o644)


def verify_files(read):
    specification()
    for name, item in SPEC["files"].items():
        data = read("/" + PREFIX + "/" + name)
        require(len(data) == item["bytes"] and sha256(data) == item["sha256"], "wrong firmware tool in ext4")
    require(read("/" + PREFIX + "/NOTICE") == notice(), "wrong firmware tool notice")
    require(read("/" + PREFIX + "/" + TABLE.name) == TABLE.read_bytes(), "wrong vendor table parser")
    for name, path in LICENSES.items():
        require(read("/" + PREFIX + "/licenses/" + name) == path.read_bytes(), "wrong firmware tool license")
