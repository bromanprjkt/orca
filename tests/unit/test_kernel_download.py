"""Exercise pinned downloads without network access or compiler execution."""

import hashlib
import http.client
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import urllib.error

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/build"))
import kernel


class Response(io.BytesIO):
    url = "https://example.invalid/pinned"


class KernelDownloadTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.target = self.folder / "package.deb"
        self.body = b"pinned fixture bytes"
        self.item = {"url": Response.url, "sha256": hashlib.sha256(self.body).hexdigest()}

    def test_network_reset_then_success_publishes_only_verified_bytes(self):
        responses = [urllib.error.URLError(ConnectionResetError(104, "fixture")), Response(self.body)]
        with patch.object(kernel.urllib.request, "urlopen", side_effect=responses) as request, \
                patch.object(kernel.time, "sleep") as sleep:
            kernel.download(self.item, self.target, maximum=len(self.body))
        self.assertEqual(request.call_count, 2)
        sleep.assert_called_once_with(1)
        self.assertEqual(self.target.read_bytes(), self.body)
        self.assertEqual(list(self.folder.iterdir()), [self.target])

    def test_partial_transfer_is_removed_before_retry(self):
        partial = Response(self.body)
        partial.read = unittest.mock.Mock(side_effect=[self.body[:3], http.client.IncompleteRead(b"x", 4)])
        with patch.object(kernel.urllib.request, "urlopen", side_effect=[partial, Response(self.body)]), \
                patch.object(kernel.time, "sleep"):
            kernel.download(self.item, self.target)
        self.assertEqual(self.target.read_bytes(), self.body)
        self.assertEqual(list(self.folder.iterdir()), [self.target])

    def test_retry_budget_and_http_errors(self):
        errors = [(TimeoutError("fixture"), 3),
                  (urllib.error.HTTPError(Response.url, 503, "fixture", {}, None), 3),
                  (urllib.error.HTTPError(Response.url, 404, "fixture", {}, None), 1)]
        for error, calls in errors:
            with self.subTest(error=type(error).__name__, calls=calls):
                with patch.object(kernel.urllib.request, "urlopen", side_effect=error) as request, \
                        patch.object(kernel.time, "sleep") as sleep, self.assertRaises(type(error)):
                    kernel.download(self.item, self.target)
                self.assertEqual(request.call_count, calls)
                self.assertEqual(sleep.call_count, calls - 1)
                self.assertEqual(list(self.folder.iterdir()), [])

    def test_integrity_redirect_and_size_errors_do_not_retry(self):
        for body, url, maximum in ((b"altered", Response.url, None),
                                   (self.body, "http://example.invalid/pinned", None),
                                   (self.body, Response.url, len(self.body) - 1)):
            response = Response(body)
            response.url = url
            with self.subTest(url=url, maximum=maximum):
                with patch.object(kernel.urllib.request, "urlopen", return_value=response) as request, \
                        patch.object(kernel.time, "sleep") as sleep, self.assertRaises(ValueError):
                    kernel.download(self.item, self.target, maximum=maximum)
                request.assert_called_once()
                sleep.assert_not_called()
                self.assertEqual(list(self.folder.iterdir()), [])

    def test_existing_file_and_racing_destination_are_preserved(self):
        self.target.write_bytes(b"existing")
        with patch.object(kernel.urllib.request, "urlopen") as request, self.assertRaises(ValueError):
            kernel.download(self.item, self.target)
        request.assert_not_called()
        self.assertEqual(self.target.read_bytes(), b"existing")
        self.target.unlink()

        def response(*args, **kwargs):
            self.target.write_bytes(b"concurrent")
            return Response(self.body)

        with patch.object(kernel.urllib.request, "urlopen", side_effect=response), \
                self.assertRaises(FileExistsError):
            kernel.download(self.item, self.target)
        self.assertEqual(self.target.read_bytes(), b"concurrent")
        self.assertEqual(list(self.folder.iterdir()), [self.target])

    def test_source_requires_https_before_opening_network(self):
        with patch.object(kernel.urllib.request, "urlopen") as request, self.assertRaises(ValueError):
            kernel.download(dict(self.item, url="http://example.invalid/pinned"), self.target)
        request.assert_not_called()
        self.assertEqual(list(self.folder.iterdir()), [])
