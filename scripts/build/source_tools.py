"""Bounded HTTPS acquisition and source identity helpers for ORCA builds."""

import errno
import hashlib
import http.client
import socket
import time
import urllib.error
import urllib.request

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
