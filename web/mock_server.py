"""Local HTTP test server backed by the firmware's C++ control classes."""

import argparse
import ctypes
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parents[1]
LIBRARY = ROOT / ".build/liblighting_mock.so"


class MockState:
    def __init__(self):
        self.library = ctypes.CDLL(str(LIBRARY))
        self.library.mockCreate.restype = ctypes.c_void_p
        self.library.mockDestroy.argtypes = [ctypes.c_void_p]
        self.library.mockApply.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int]
        self.library.mockApply.restype = ctypes.c_bool
        self.library.mockSetLdr.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
        self.library.mockSetLdr.restype = ctypes.c_bool
        self.library.mockStep.argtypes = [ctypes.c_void_p]
        self.library.mockStatus.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
        self.library.mockStatus.restype = ctypes.c_bool
        self.pointer = self.library.mockCreate()
        if not self.pointer:
            raise RuntimeError("C++ mock controller could not be created")
        self.lock = threading.Lock()
        self.steps = 0
        self.stop = threading.Event()
        self.worker = threading.Thread(target=self._step_loop, daemon=True)
        self.worker.start()

    def _step_loop(self):
        while not self.stop.wait(0.01):
            with self.lock:
                self.library.mockStep(self.pointer)
                self.steps += 1

    def status(self):
        buffer = ctypes.create_string_buffer(2048)
        with self.lock:
            if not self.library.mockStatus(self.pointer, buffer, len(buffer)):
                raise RuntimeError("status buffer too small")
        return json.loads(buffer.value)

    def apply(self, channel, mode=-1, manual=-1, target=-1):
        with self.lock:
            return self.library.mockApply(self.pointer, channel, mode, manual, target)

    def set_ldr(self, channel, percent):
        with self.lock:
            return self.library.mockSetLdr(self.pointer, channel, percent)

    def close(self):
        self.stop.set()
        self.worker.join(timeout=1)
        with self.lock:
            self.library.mockDestroy(self.pointer)


def parse_percent(value):
    if not re.fullmatch(r"\d{1,3}", value):
        raise ValueError("Percent must be an integer from 0 to 100")
    number = int(value)
    if number > 100:
        raise ValueError("Percent must be an integer from 0 to 100")
    return number


class Handler(BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        pass

    def send_bytes(self, status, body, content_type):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def send_json(self, status, data):
        self.send_bytes(status, json.dumps(data, separators=(",", ":")).encode(), "application/json; charset=utf-8")

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == "/api/status":
            self.send_json(200, self.server.state.status())
            return
        assets = {"/": ("index.html", "text/html"),
                  "/style.css": ("style.css", "text/css"),
                  "/app.js": ("app.js", "text/javascript")}
        if path not in assets:
            self.send_json(404, {"error": "not_found"})
            return
        filename, media_type = assets[path]
        self.send_bytes(200, (ROOT / "web" / filename).read_bytes(), media_type + "; charset=utf-8")

    def do_POST(self):
        path = urlsplit(self.path).path
        channel_match = re.fullmatch(r"/api/channels/([1-3])", path)
        sensor_match = re.fullmatch(r"/mock/ldr/([1-3])", path)
        if not channel_match and not sensor_match:
            self.send_json(400, {"error": "invalid_channel"})
            return
        if self.headers.get("Content-Type", "").split(";", 1)[0] != "application/x-www-form-urlencoded":
            self.send_json(415, {"error": "unsupported_media_type"})
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if length < 1 or length > 256:
                raise ValueError("invalid length")
            body = self.rfile.read(length).decode("ascii")
            query = urlsplit(self.path).query
            fields = parse_qs("&".join(part for part in (query, body) if part),
                              strict_parsing=True, keep_blank_values=True)
            if not fields or any(len(value) != 1 for value in fields.values()):
                raise ValueError("missing or duplicate field")
            if sensor_match:
                if set(fields) != {"percent"}:
                    raise ValueError("invalid sensor field")
                percent = parse_percent(fields["percent"][0])
                self.server.state.set_ldr(int(sensor_match[1]), percent)
            else:
                if set(fields) - {"mode", "manualPercent", "targetPercent"}:
                    raise ValueError("unknown field")
                mode = -1
                if "mode" in fields:
                    modes = {"off": 0, "manual": 1, "auto": 2}
                    if fields["mode"][0] not in modes:
                        raise ValueError("invalid mode")
                    mode = modes[fields["mode"][0]]
                manual = parse_percent(fields["manualPercent"][0]) if "manualPercent" in fields else -1
                target = parse_percent(fields["targetPercent"][0]) if "targetPercent" in fields else -1
                if not self.server.state.apply(int(channel_match[1]), mode, manual, target):
                    raise ValueError("invalid command")
        except (ValueError, UnicodeDecodeError):
            self.send_json(400, {"error": "invalid_command"})
            return
        self.send_json(200, self.server.state.status())


def create_server(host="127.0.0.1", port=8765):
    server = ThreadingHTTPServer((host, port), Handler)
    server.daemon_threads = True
    server.state = MockState()
    return server


def main():
    parser = argparse.ArgumentParser(description="Three-zone local MOCK server")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    args = parser.parse_args()
    server = create_server(args.host, args.port)
    print(f"MOCK panel: http://{server.server_address[0]}:{server.server_address[1]}/", flush=True)
    try:
        server.serve_forever(poll_interval=0.05)
    except KeyboardInterrupt:
        pass
    finally:
        server.shutdown()
        server.server_close()
        server.state.close()


if __name__ == "__main__":
    main()
