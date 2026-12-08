import concurrent.futures
import sys
import threading
import time
import unittest
from pathlib import Path
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from mock_server import create_server


class ApiTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = create_server(port=0)
        cls.base = f"http://127.0.0.1:{cls.server.server_address[1]}"
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.thread.join(timeout=2)
        cls.server.server_close()
        cls.server.state.close()

    def request(self, path, fields=None, content_type="application/x-www-form-urlencoded"):
        payload = None if fields is None else (fields if isinstance(fields, bytes) else urlencode(fields).encode())
        request = Request(self.base + path, data=payload,
                          headers={"Content-Type": content_type} if payload is not None else {})
        try:
            with urlopen(request, timeout=3) as response:
                return response.status, response.read()
        except HTTPError as error:
            with error:
                return error.code, error.read()

    def status(self):
        import json
        code, body = self.request("/api/status")
        self.assertEqual(code, 200)
        return json.loads(body)

    def test_01_assets_and_safe_start(self):
        for path, marker in [("/", "Bölge".encode()), ("/style.css", b"zone-card"), ("/app.js", b"/api/status")]:
            code, body = self.request(path)
            self.assertEqual(code, 200)
            self.assertIn(marker, body)
        result = self.status()
        self.assertFalse(result["physicalGateEnabled"])
        self.assertEqual(len(result["channels"]), 3)
        self.assertTrue(all(c["mode"] == "off" and c["rmsCommandPercent"] == 0 and not c["triggerRequested"]
                            for c in result["channels"]))

    def test_02_manual_independent_and_auto(self):
        for channel, percent in [(1, 30), (2, 75), (3, 10)]:
            self.assertEqual(self.request(f"/api/channels/{channel}", {"mode": "manual", "manualPercent": percent})[0], 200)
        time.sleep(0.85)
        channels = self.status()["channels"]
        for channel, percent in zip(channels, [30, 75, 10]):
            self.assertAlmostEqual(channel["rmsCommandPercent"], percent, delta=1)
        self.assertEqual(self.request("/mock/ldr/2", {"percent": 20})[0], 200)
        self.assertEqual(self.request("/api/channels/2", {"mode": "auto", "targetPercent": 80})[0], 200)
        time.sleep(0.9)
        bright = self.status()["channels"]
        self.assertGreater(bright[1]["rmsCommandPercent"], 90)
        self.assertAlmostEqual(bright[0]["rmsCommandPercent"], 30, delta=1)
        self.assertAlmostEqual(bright[2]["rmsCommandPercent"], 10, delta=1)
        self.assertEqual(self.request("/mock/ldr/2", {"percent": 90})[0], 200)
        time.sleep(0.9)
        dark = self.status()["channels"]
        self.assertLess(dark[1]["rmsCommandPercent"], bright[1]["rmsCommandPercent"] - 30)
        self.assertAlmostEqual(dark[0]["rmsCommandPercent"], 30, delta=1)

    def test_03_invalid_requests_and_off(self):
        before = self.status()
        invalid = [("/api/channels/4", {"mode": "manual"}),
                   ("/api/channels/1", {"mode": "invalid"}),
                   ("/api/channels/1", {"manualPercent": -1}),
                   ("/api/channels/1", {"manualPercent": 101}),
                   ("/api/channels/1", {"targetPercent": "4.5"}),
                   ("/api/channels/1", {"unknown": 1}),
                   ("/api/channels/1", b"manualPercent=10&manualPercent=20")]
        for path, fields in invalid:
            self.assertEqual(self.request(path, fields)[0], 400)
        self.assertEqual(self.request("/api/channels/1", {"mode": "manual"}, "application/json")[0], 415)
        after = self.status()
        for a, b in zip(before["channels"], after["channels"]):
            self.assertEqual((a["mode"], a["manualPercent"], a["targetPercent"]),
                             (b["mode"], b["manualPercent"], b["targetPercent"]))
        code, body = self.request("/api/channels/2", {"mode": "off"})
        self.assertEqual(code, 200)
        import json
        channel = json.loads(body)["channels"][1]
        self.assertEqual(channel["rmsCommandPercent"], 0)
        self.assertFalse(channel["triggerRequested"])

    def test_04_concurrent_requests_and_disconnection(self):
        def configure(channel, percent):
            for _ in range(12):
                assert self.request(f"/api/channels/{channel}", {"manualPercent": percent, "mode": "manual"})[0] == 200

        with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
            list(pool.map(lambda args: configure(*args), [(1, 25), (2, 55), (3, 85)]))
        time.sleep(0.9)
        channels = self.status()["channels"]
        for channel, percent in zip(channels, [25, 55, 85]):
            self.assertEqual(channel["mode"], "manual")
            self.assertAlmostEqual(channel["rmsCommandPercent"], percent, delta=1)
        self.server.shutdown()
        self.thread.join(timeout=2)
        with self.server.state.lock:
            before = self.server.state.steps
        time.sleep(0.3)
        with self.server.state.lock:
            after = self.server.state.steps
        self.assertGreater(after, before + 10)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.assertEqual(self.status()["channels"][0]["mode"], "manual")


if __name__ == "__main__":
    unittest.main()
