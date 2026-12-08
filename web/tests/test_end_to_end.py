"""Independent HTTP regressions against the shared C++ firmware controller."""

import concurrent.futures
import json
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


class EndToEndTests(unittest.TestCase):
    def setUp(self):
        self.server = create_server(port=0)
        self.base = f"http://127.0.0.1:{self.server.server_address[1]}"
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.thread.join(timeout=2)
        self.server.server_close()
        self.server.state.close()

    def request(self, path, fields=None, content_type="application/x-www-form-urlencoded"):
        body = None if fields is None else (fields if isinstance(fields, bytes) else urlencode(fields).encode())
        req = Request(self.base + path, data=body,
                      headers={"Content-Type": content_type} if body is not None else {})
        try:
            with urlopen(req, timeout=3) as response:
                return response.status, json.loads(response.read())
        except HTTPError as error:
            with error:
                return error.code, json.loads(error.read())

    def status(self):
        code, data = self.request("/api/status")
        self.assertEqual(code, 200)
        return data

    def test_safe_start_and_restart(self):
        for _ in range(2):
            data = self.status()
            self.assertFalse(data["physicalGateEnabled"])
            self.assertTrue(all(c["mode"] == "off" and c["rmsCommandPercent"] == 0
                                and not c["triggerRequested"] for c in data["channels"]))
            self.request("/api/channels/1", {"mode": "manual", "manualPercent": 100})
            self.server.shutdown()
            self.thread.join(timeout=2)
            self.server.server_close()
            self.server.state.close()
            self.server = create_server(port=0)
            self.base = f"http://127.0.0.1:{self.server.server_address[1]}"
            self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
            self.thread.start()

    def test_manual_rms_and_channel_settings(self):
        self.assertEqual(self.request("/api/channels/1", {"mode": "manual", "manualPercent": 50})[0], 200)
        self.assertEqual(self.request("/api/channels/2", {"mode": "manual", "manualPercent": 100})[0], 200)
        self.assertEqual(self.request("/api/channels/3", {"mode": "auto", "targetPercent": 80})[0], 200)
        time.sleep(1.2)
        zones = self.status()["channels"]
        self.assertAlmostEqual(zones[0]["idealRmsVolts"], 12, delta=0.05)
        self.assertAlmostEqual(zones[1]["idealRmsVolts"], 24, delta=0.05)
        self.assertEqual([(c["mode"], c["manualPercent"], c["targetPercent"]) for c in zones],
                         [("manual", 50, 50), ("manual", 100, 50), ("auto", 0, 80)])
        for c in zones:
            self.assertAlmostEqual(c["idealRmsVolts"], c["rmsCommandPercent"] * 0.24, delta=0.005)
            self.assertTrue(0 <= c["phaseAngleDegrees"] <= 180)
            self.assertTrue(0 <= c["triggerDelayUs"] <= 10000)

    def test_auto_response_and_mode_transitions(self):
        self.request("/api/channels/3", {"mode": "auto", "targetPercent": 80})
        self.request("/mock/ldr/3", {"percent": 0})
        time.sleep(1.1)
        dark = self.status()["channels"][2]
        self.request("/mock/ldr/3", {"percent": 100})
        time.sleep(1.1)
        bright = self.status()["channels"][2]
        self.assertGreater(dark["rmsCommandPercent"], bright["rmsCommandPercent"] + 50)
        self.request("/api/channels/3", {"mode": "manual", "manualPercent": 40})
        time.sleep(0.5)
        before = self.status()["channels"][2]["rmsCommandPercent"]
        self.request("/mock/ldr/3", {"percent": 0})
        time.sleep(0.5)
        self.assertAlmostEqual(self.status()["channels"][2]["rmsCommandPercent"], before, delta=0.1)
        self.request("/api/channels/3", {"mode": "auto"})
        self.request("/api/channels/3", {"mode": "off"})
        off = self.status()["channels"][2]
        self.assertEqual(off["rmsCommandPercent"], 0)
        self.assertFalse(off["triggerRequested"])

    def test_invalid_requests_are_atomic(self):
        self.request("/api/channels/1", {"mode": "manual", "manualPercent": 50})
        before = self.status()["channels"][0]
        cases = [("/api/channels/0", {"mode": "off"}, 400),
                 ("/api/channels/4", {"mode": "off"}, 400),
                 ("/api/channels/1", {}, 400),
                 ("/api/channels/1", {"mode": "wrong"}, 400),
                 ("/api/channels/1", {"manualPercent": 101}, 400),
                 ("/api/channels/1", {"targetPercent": -1}, 400),
                 ("/api/channels/1", {"manualPercent": "0.5"}, 400),
                 ("/api/channels/1", b"mode=off&mode=manual", 400),
                 ("/api/channels/1", b"mode=off&garbage=1", 400)]
        for path, fields, expected in cases:
            self.assertEqual(self.request(path, fields)[0], expected)
        self.assertEqual(self.request("/api/channels/1", {"mode": "off"}, "application/json")[0], 415)
        after = self.status()["channels"][0]
        self.assertEqual((before["mode"], before["manualPercent"]),
                         (after["mode"], after["manualPercent"]))

    def test_concurrent_requests_and_network_loss(self):
        def configure(channel, percent):
            for _ in range(15):
                self.assertEqual(self.request(f"/api/channels/{channel}",
                                              {"mode": "manual", "manualPercent": percent})[0], 200)
        with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
            list(pool.map(lambda pair: configure(*pair), [(1, 20), (2, 50), (3, 80)]))
        time.sleep(1)
        self.assertEqual([c["manualPercent"] for c in self.status()["channels"]], [20, 50, 80])
        self.server.shutdown()
        self.thread.join(timeout=2)
        with self.server.state.lock:
            steps = self.server.state.steps
        time.sleep(0.2)
        with self.server.state.lock:
            self.assertGreater(self.server.state.steps, steps + 10)


if __name__ == "__main__":
    unittest.main()
