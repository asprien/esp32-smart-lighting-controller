"""Render the local panel in Chrome and compare visible fields with the API."""

import json
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from urllib.parse import urlencode
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from mock_server import create_server


class BrowserTests(unittest.TestCase):
    def test_three_zone_panel_matches_api(self):
        chrome = shutil.which("google-chrome") or shutil.which("chromium")
        if not chrome:
            self.skipTest("Chrome/Chromium kurulu değil")
        server = create_server(port=0)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        base = f"http://127.0.0.1:{server.server_address[1]}"
        try:
            for channel, percent in [(1, 25), (2, 50), (3, 75)]:
                body = urlencode({"percent": percent}).encode()
                with urlopen(Request(f"{base}/mock/ldr/{channel}", body,
                                     {"Content-Type": "application/x-www-form-urlencoded"}), timeout=3):
                    pass
            for channel, percent in [(1, 50), (2, 100)]:
                body = urlencode({"mode": "manual", "manualPercent": percent}).encode()
                with urlopen(Request(f"{base}/api/channels/{channel}", body,
                                     {"Content-Type": "application/x-www-form-urlencoded"}), timeout=3):
                    pass
            body = urlencode({"mode": "auto", "targetPercent": 80}).encode()
            with urlopen(Request(f"{base}/api/channels/3", body,
                                 {"Content-Type": "application/x-www-form-urlencoded"}), timeout=3):
                pass
            time.sleep(1.1)
            with urlopen(f"{base}/api/status", timeout=3) as response:
                data = json.load(response)
            with tempfile.TemporaryDirectory(prefix="lighting_browser_") as profile:
                completed = subprocess.run(
                    [chrome, "--headless", "--no-sandbox", "--disable-gpu", "--disable-dev-shm-usage",
                     "--disable-background-networking", f"--user-data-dir={profile}",
                     "--virtual-time-budget=3000", "--dump-dom", base + "/"],
                    capture_output=True, text=True, timeout=30)
            self.assertEqual(completed.returncode, 0, completed.stderr[-1000:])
            dom = completed.stdout
            for channel in data["channels"]:
                marker = f'data-channel="{channel["id"]}"'
                start = dom.find(marker)
                self.assertGreaterEqual(start, 0)
                next_card = dom.find('data-channel="', start + len(marker))
                card = dom[start:next_card if next_card >= 0 else None]
                expected_rms = f'{channel["idealRmsVolts"]:.1f}'.replace(".", ",")
                expected_angle = f'{channel["phaseAngleDegrees"]:.1f}'.replace(".", ",")
                self.assertRegex(card, rf'data-field="rms">{re.escape(expected_rms)} V</strong>')
                self.assertRegex(card, rf'data-field="angle">{re.escape(expected_angle)}°</strong>')
                self.assertIn(f'data-field="ldr">{channel["ldrPercent"]}%</strong>', card)
                self.assertIn(f'data-field="targetLabel">{channel["targetPercent"]}%</strong>', card)
            self.assertIn('data-field="state">Manuel</span>', dom)
            self.assertIn('data-field="state">Otomatik</span>', dom)
        finally:
            server.shutdown()
            thread.join(timeout=2)
            server.server_close()
            server.state.close()
