"""Tests for the routes of dashboard/bridge.py (no VM needed)."""

import sys
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "dashboard"))
import bridge  # noqa: E402  (path set above)


class StaticRoutes(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), bridge.make_handler(bridge.Hub()))
        cls.base = f"http://127.0.0.1:{cls.server.server_address[1]}"
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def get(self, path):
        return urllib.request.urlopen(self.base + path, timeout=5)

    def assert_not_found(self, path):
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            self.get(path)
        self.assertEqual(ctx.exception.code, 404)

    def test_index_is_served(self):
        with self.get("/") as r:
            self.assertEqual(r.status, 200)
            self.assertIn("text/html", r.headers["Content-Type"])

    def test_font_is_served_as_woff2(self):
        with self.get("/fonts/libre-franklin-latin.woff2") as r:
            self.assertEqual(r.status, 200)
            self.assertEqual(r.headers["Content-Type"], "font/woff2")
            self.assertEqual(r.read(4), b"wOF2")

    def test_missing_font_is_not_found(self):
        self.assert_not_found("/fonts/no-such-font.woff2")

    def test_only_woff2_files_are_served(self):
        self.assert_not_found("/fonts/OFL.txt")

    def test_path_cannot_leave_the_fonts_folder(self):
        self.assert_not_found("/fonts/../bridge.py")
        self.assert_not_found("/fonts/%2e%2e/bridge.py")
        self.assert_not_found("/fonts/..%2fbridge.woff2")

    def post_command(self, origin):
        headers = {"Content-Type": "application/json"}
        if origin is not None:
            headers["Origin"] = origin
        req = urllib.request.Request(self.base + "/cmd", data=b'{"cmd":"reset"}', headers=headers)
        with self.assertRaises(urllib.error.HTTPError) as ctx:
            urllib.request.urlopen(req, timeout=5)
        return ctx.exception.code

    def test_command_from_another_site_is_refused(self):
        # Any page open in the browser could otherwise post driver commands.
        self.assertEqual(self.post_command("http://example.com"), 403)

    def test_command_from_the_dashboard_is_accepted(self):
        # Not connected to a VM in this test, so an accepted command gets 503.
        port = self.server.server_address[1]
        self.assertEqual(self.post_command(f"http://localhost:{port}"), 503)
        self.assertEqual(self.post_command(f"http://127.0.0.1:{port}"), 503)
        self.assertEqual(self.post_command(None), 503)


if __name__ == "__main__":
    unittest.main()
