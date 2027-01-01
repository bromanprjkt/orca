"""Read the two pinned Alpine APK v2 packages for the ORCA C probe."""

import errno
import hashlib
import http.client
import io
from pathlib import Path
import socket
import subprocess
import tarfile
import time
import urllib.error
import urllib.request
import zlib


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def retryable_download_error(error):
    if isinstance(error, urllib.error.HTTPError):
        return error.code in (408, 429, 500, 502, 503, 504)
    reason = error.reason if isinstance(error, urllib.error.URLError) else error
    return (isinstance(reason, (ConnectionError, TimeoutError, http.client.IncompleteRead))
            or isinstance(reason, OSError) and reason.errno in
            (errno.ENETUNREACH, errno.EHOSTUNREACH, errno.ENETDOWN, errno.ETIMEDOUT)
            or isinstance(reason, socket.gaierror) and reason.errno == socket.EAI_AGAIN)


def fetch(item):
    url = item["url"]
    require(url.startswith("https://"), "HTTPS required")
    for attempt in range(3):
        try:
            with urllib.request.urlopen(url, timeout=45) as response:
                require(response.url.startswith("https://"), "insecure redirect")
                data = response.read(8 * 1024 * 1024 + 1)
            break
        except (urllib.error.URLError, ConnectionError, TimeoutError, http.client.IncompleteRead) as error:
            retry = retryable_download_error(error)
            if isinstance(error, urllib.error.HTTPError):
                error.close()
            if attempt == 2 or not retry:
                raise
            time.sleep(attempt + 1)
    require(len(data) <= 8 * 1024 * 1024, "download exceeds 8 MiB")
    require(sha256(data) == item["sha256"], f"SHA-256 mismatch for {url}")
    return data


def gzip_member(data):
    stream = zlib.decompressobj(16 + zlib.MAX_WBITS)
    decoded = stream.decompress(data)
    require(stream.eof, "incomplete APK member")
    return decoded, stream.unused_data


def read_member(blob, name):
    with tarfile.open(fileobj=io.BytesIO(blob), mode="r:") as tar:
        entry = tar.getmember(name)
        require(entry.isfile(), f"expected regular file {name}")
        return tar.extractfile(entry).read()


def verified_payload(data, name, spec, key):
    # The APK v2 signature covers the compressed control member. Its datahash
    # covers the compressed payload, including the tar headers.
    signatures, rest = gzip_member(data)
    control, payload = gzip_member(rest)
    signature = key.with_suffix(".sig")
    signature.write_bytes(read_member(signatures, ".SIGN.RSA." + key.name))
    subprocess.run(
        ["openssl", "dgst", "-sha1", "-verify", key, "-signature", signature],
        input=rest[:len(rest) - len(payload)], check=True, stdout=subprocess.PIPE,
    )
    info = read_member(control, ".PKGINFO").decode().splitlines()
    fields = {"pkgname": name, "arch": "aarch64", "pkgver": spec["version"],
              "commit": spec["aports_commit"], "datahash": sha256(payload)}
    for field, value in fields.items():
        require(f"{field} = {value}" in info, f"{name}: invalid {field}")
    return payload


def prepare_sysroot(work, spec):
    root = work / "sysroot"
    root.mkdir()
    key = work / Path(spec["key"]["url"]).name
    key.write_bytes(fetch(spec["key"]))
    for name, item in spec["packages"].items():
        payload = verified_payload(fetch(item), name, spec, key)
        with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as tar:
            # No package scripts, symlinks from the archive or host installation.
            for entry in tar:
                if entry.name.startswith("usr/include/") or entry.name in {
                    "lib/ld-musl-aarch64.so.1", "usr/lib/Scrt1.o",
                    "usr/lib/crti.o", "usr/lib/crtn.o",
                }:
                    if entry.isfile():
                        tar.extract(entry, root, filter="data")
    loader = root / "lib/ld-musl-aarch64.so.1"
    require(loader.is_file(), "missing musl loader")
    (root / "lib/libc.musl-aarch64.so.1").symlink_to(loader.name)
    (root / "usr/lib/libc.so").symlink_to("../../lib/" + loader.name)
    return root
