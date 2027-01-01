"""Exercise the shared small-tool download used by the ARM64 Qt compiler."""

import errno
import hashlib
import http.client
import io
from pathlib import Path
import socket
import ssl
import sys
import unittest
from unittest.mock import patch
import urllib.error

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/build"))
import alpine_sysroot as source


class SysrootDownloadTests(unittest.TestCase):
    def setUp(self):
        self.body = b"locked dependency"
        self.item = {"url": "https://example.invalid/lld.deb", "sha256": hashlib.sha256(self.body).hexdigest()}

    def response(self, data=None, url=None):
        reply = io.BytesIO(self.body if data is None else data)
        reply.url = self.item["url"] if url is None else url
        return reply

    def test_unreachable_network_then_success(self):
        failure = urllib.error.URLError(OSError(errno.ENETUNREACH, "fixture"))
        with patch.object(source.urllib.request, "urlopen", side_effect=[failure, self.response()]) as request, \
                patch.object(source.time, "sleep") as sleep:
            self.assertEqual(source.fetch(self.item), self.body)
        self.assertEqual(request.call_count, 2)
        sleep.assert_called_once_with(1)

    def test_transient_error_classification(self):
        for error in (OSError(errno.ENETUNREACH, "fixture"), OSError(errno.EHOSTUNREACH, "fixture"),
                      OSError(errno.ENETDOWN, "fixture"), OSError(errno.ETIMEDOUT, "fixture"),
                      ConnectionResetError(), TimeoutError(), socket.gaierror(socket.EAI_AGAIN, "fixture"),
                      http.client.IncompleteRead(b"partial", 5)):
            with self.subTest(error=repr(error)):
                self.assertTrue(source.retryable_download_error(error))
                self.assertTrue(source.retryable_download_error(urllib.error.URLError(error)))
        for error in (ssl.SSLCertVerificationError("fixture"), ValueError("fixture"),
                      socket.gaierror(socket.EAI_NONAME, "fixture"), OSError(errno.EACCES, "fixture")):
            with self.subTest(error=repr(error)):
                self.assertFalse(source.retryable_download_error(error))

    def test_network_retry_budget(self):
        failure = urllib.error.URLError(OSError(errno.ENETUNREACH, "fixture"))
        with patch.object(source.urllib.request, "urlopen", side_effect=failure) as request, \
                patch.object(source.time, "sleep") as sleep, self.assertRaises(urllib.error.URLError):
            source.fetch(self.item)
        self.assertEqual(request.call_count, 3)
        self.assertEqual([call.args[0] for call in sleep.call_args_list], [1, 2])

    def test_http_and_certificate_failures(self):
        for code, calls in ((503, 3), (429, 3), (404, 1), (403, 1)):
            failure = urllib.error.HTTPError(self.item["url"], code, "fixture", {}, None)
            with self.subTest(code=code), patch.object(source.urllib.request, "urlopen", side_effect=failure) as request, \
                    patch.object(source.time, "sleep"), self.assertRaises(urllib.error.HTTPError):
                source.fetch(self.item)
            self.assertEqual(request.call_count, calls)
        failure = urllib.error.URLError(ssl.SSLCertVerificationError("fixture"))
        with patch.object(source.urllib.request, "urlopen", side_effect=failure) as request, \
                patch.object(source.time, "sleep") as sleep, self.assertRaises(urllib.error.URLError):
            source.fetch(self.item)
        request.assert_called_once()
        sleep.assert_not_called()

    def test_digest_redirect_and_size_checks_never_retry(self):
        replies = [self.response(b"altered"), self.response(url="http://example.invalid/lld.deb"),
                   self.response(b"x" * (8 * 1024 * 1024 + 1))]
        for reply in replies:
            with patch.object(source.urllib.request, "urlopen", return_value=reply) as request, \
                    patch.object(source.time, "sleep") as sleep, self.assertRaises(ValueError):
                source.fetch(self.item)
            request.assert_called_once()
            sleep.assert_not_called()

    def test_non_https_source_never_opens_network(self):
        with patch.object(source.urllib.request, "urlopen") as request, self.assertRaises(ValueError):
            source.fetch(dict(self.item, url="http://example.invalid/lld.deb"))
        request.assert_not_called()
