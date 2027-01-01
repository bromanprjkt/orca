"""Prepare pinned native OpenSSL for the ORCA lab metadata tests."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import errno
import hashlib
import http.client
import io
import json
from pathlib import Path
import platform
import re
import socket
import subprocess
import tarfile
import tempfile
import time
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "build/security/openssl.json"
BASE = ROOT / "build/rootfs/alpine.json"

CONFIG = b"""openssl_conf = openssl_init
[openssl_init]
providers = providers
[providers]
default = default_provider
[default_provider]
activate = 1
"""
WRAPPER = b'''#!/bin/sh
set -eu
bundle=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
unset LD_LIBRARY_PATH LD_PRELOAD OPENSSL_CONF_INCLUDE
OPENSSL_CONF="$bundle/openssl.cnf"
OPENSSL_MODULES="$bundle/providers"
export OPENSSL_CONF OPENSSL_MODULES
exec "$bundle/lib/ld-musl-x86_64.so.1" --library-path "$bundle/lib" "$bundle/libexec/openssl" "$@"
'''


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def specification():
    spec = json.loads(LOCK.read_text())
    require(spec["architecture"] == "x86_64" and spec["provider"] == "default"
            and spec["algorithm"] == "ML-DSA-87", "unexpected OpenSSL profile")
    require(re.fullmatch(r"3\.(?:[5-9]|[1-9][0-9]+)\.[0-9]+", spec["openssl"]),
            "OpenSSL 3.5 or newer in the 3.x series is required")
    require(spec["repository"] == "https://dl-cdn.alpinelinux.org/alpine/v3.25/main/x86_64/"
            and set(spec["packages"]) == {"openssl", "libcrypto3", "libssl3", "musl"},
            "unexpected native OpenSSL packages")
    expected = {"libexec/openssl", "lib/libcrypto.so.3", "lib/libssl.so.3",
                "lib/ld-musl-x86_64.so.1"}
    require(set(spec["files"]) == expected, "unexpected native OpenSSL files")
    for item in spec["packages"].values():
        require(re.fullmatch(r"[0-9][A-Za-z0-9_.+-]*", item["version"])
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                and re.fullmatch(r"[0-9a-f]{40}", item["aports_commit"])
                and item["license"] and 0 < item["bytes"] <= 8 * 1024 ** 2,
                "invalid OpenSSL package pin")
    for name, item in spec["files"].items():
        source = Path(item["source"])
        require(item["package"] in spec["packages"] and not source.is_absolute()
                and ".." not in source.parts and 64 < item["bytes"] <= 8 * 1024 ** 2
                and re.fullmatch(r"[0-9a-f]{64}", item["sha256"])
                and item["mode"] == ("0700" if name in {"libexec/openssl",
                    "lib/ld-musl-x86_64.so.1"} else "0600"), "invalid OpenSSL file pin")
    return spec


def fetch(item, cache=None):
    if cache is not None:
        path = cache / Path(item["url"]).name
        require(path.is_file() and not path.is_symlink(), "missing cached OpenSSL input")
        require(path.stat().st_size <= 8 * 1024 ** 2, "oversized OpenSSL input")
        data = path.read_bytes()
    else:
        require(item["url"].startswith("https://"), "HTTPS required")
        for attempt in range(3):
            try:
                with urllib.request.urlopen(item["url"], timeout=30) as response:
                    require(response.url.startswith("https://"), "insecure OpenSSL input redirect")
                    data = response.read(8 * 1024 ** 2 + 1)
                break
            except (urllib.error.URLError, ConnectionError, TimeoutError, http.client.IncompleteRead) as error:
                reason = error.reason if isinstance(error, urllib.error.URLError) else error
                retry = (error.code in {408, 429, 500, 502, 503, 504} if isinstance(error, urllib.error.HTTPError)
                         else isinstance(reason, (ConnectionError, TimeoutError, http.client.IncompleteRead))
                         or isinstance(reason, OSError) and reason.errno in
                         (errno.ENETUNREACH, errno.EHOSTUNREACH, errno.ENETDOWN, errno.ETIMEDOUT)
                         or isinstance(reason, socket.gaierror) and reason.errno == socket.EAI_AGAIN)
                if isinstance(error, urllib.error.HTTPError):
                    error.close()
                if attempt == 2 or not retry:
                    raise
                time.sleep(attempt + 1)
    require(len(data) <= 8 * 1024 ** 2 and digest(data) == item["sha256"],
            "OpenSSL input checksum mismatch")
    return data


def member(data, name, size=None):
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz", ignore_zeros=True) as archive:
        entries = [item for item in archive.getmembers() if item.name == name]
        require(len(entries) == 1 and entries[0].isfile()
                and 0 < entries[0].size <= 8 * 1024 ** 2
                and (size is None or entries[0].size == size), "invalid OpenSSL archive member")
        return archive.extractfile(entries[0]).read()


def package_info(data, name, item):
    lines = member(data, ".PKGINFO").decode().splitlines()
    fields = {"pkgname": name, "pkgver": item["version"], "arch": "x86_64",
              "commit": item["aports_commit"], "license": item["license"], "origin": item["origin"]}
    for field, value in fields.items():
        require([line for line in lines if line.startswith(field + " = ")] ==
                [field + " = " + value], "unexpected native OpenSSL package metadata")


def selected(data, item):
    content = member(data, item["source"], item["bytes"])
    require(digest(content) == item["sha256"] and content[:6] == b"\x7fELF\x02\x01"
            and int.from_bytes(content[18:20], "little") == 62, "unexpected native OpenSSL ELF")
    return content


def verify_elf(path, item):
    dynamic = subprocess.check_output(["readelf", "-dW", path], text=True, timeout=10)
    require(not re.search(r"\((?:RPATH|RUNPATH)\)", dynamic), "unexpected OpenSSL library search path")
    require(re.findall(r"\(NEEDED\).*?\[([^]]+)\]", dynamic) == item["needed"],
            "unexpected OpenSSL library dependencies")


def check_backend(program, spec):
    version = subprocess.check_output([program, "version"], text=True, timeout=10).strip()
    require(version.startswith("OpenSSL " + spec["openssl"] + " "), "wrong native OpenSSL version")
    algorithms = subprocess.check_output([program, "list", "-signature-algorithms", "-provider", "default"],
                                        text=True, timeout=10)
    require(any(re.search(r"\bML-DSA-87\b", line) and "@ default" in line
                for line in algorithms.splitlines()), "ML-DSA-87 default provider is unavailable")
    return version


def prepare(output, cache=None):
    require(platform.system() == "Linux" and platform.machine() == "x86_64",
            "native OpenSSL preparation requires Linux x86_64")
    output = output.absolute()
    require(not output.exists() and not output.is_symlink(), "use a new OpenSSL output directory")
    spec = specification()
    base = json.loads(BASE.read_text())
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="orca-openssl-", dir=output.parent) as directory:
        work = Path(directory)
        keys = work / "keys"
        keys.mkdir(mode=0o700)
        key_spec = base["keys"]["x86_64"]
        key = keys / Path(key_spec["url"]).name
        key.write_bytes(fetch(key_spec, cache))
        bootstrap = fetch(base["host"]["apk"], cache)
        apk = work / "apk.static"
        apk.write_bytes(member(bootstrap, "sbin/apk.static"))
        signature = work / "apk.static.sig"
        signature.write_bytes(member(bootstrap, "sbin/apk.static.SIGN.RSA.sha256." + key.name))
        subprocess.run(["openssl", "dgst", "-sha256", "-verify", key, "-signature", signature, apk],
                       check=True, capture_output=True, timeout=10)
        apk.chmod(0o700)

        def acquire(name):
            item = spec["packages"][name]
            filename = name + "-" + item["version"] + ".apk"
            data = fetch(dict(item, url=spec["repository"] + filename), cache)
            require(len(data) == item["bytes"], "wrong OpenSSL package size")
            path = work / filename
            path.write_bytes(data)
            return name, (path, data)

        with ThreadPoolExecutor(max_workers=4) as pool:
            packages = dict(pool.map(acquire, sorted(spec["packages"])))
        subprocess.run([apk, "--no-network", "--keys-dir", keys, "verify",
                        *[path for path, data in packages.values()]],
                       check=True, capture_output=True, timeout=20)
        for name, (path, data) in packages.items():
            package_info(data, name, spec["packages"][name])
        stage = work / "bundle"
        stage.mkdir(mode=0o700)
        for name in ("bin", "lib", "libexec", "providers"):
            (stage / name).mkdir(mode=0o700)
        for name, item in spec["files"].items():
            path = stage / name
            path.write_bytes(selected(packages[item["package"]][1], item))
            path.chmod(int(item["mode"], 8))
            verify_elf(path, item)
        (stage / "openssl.cnf").write_bytes(CONFIG)
        (stage / "bin/openssl").write_bytes(WRAPPER)
        (stage / "bin/openssl").chmod(0o700)
        program = stage / "bin/openssl"
        version = check_backend(program, spec)
        report = {"openssl": version, "algorithm": spec["algorithm"], "provider": spec["provider"],
                  "lock_sha256": digest(LOCK.read_bytes()), "packages": spec["packages"]}
        (stage / "manifest.json").write_text(json.dumps(report, indent=2) + "\n")
        stage.rename(output)
    return output / "bin/openssl"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--inputs", type=Path, help="directory containing pinned APKs and the public key")
    arguments = parser.parse_args()
    print(prepare(arguments.output, arguments.inputs))
