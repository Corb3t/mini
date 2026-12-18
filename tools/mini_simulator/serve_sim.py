#!/usr/bin/env python3
import http.server
import json
import os
import struct
import subprocess
import sys
import tempfile
import threading
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
UI_DIR = Path(__file__).resolve().parent
BUILD_DIR = Path(tempfile.gettempdir()) / "jetkvm-mini-sim-build"
SIM_BIN = BUILD_DIR / "jetkvm_mini_simulator"


def ppm_to_png(ppm_bytes: bytes) -> bytes:
    header_end = ppm_bytes.index(b"\n255\n") + 5
    rgb = ppm_bytes[header_end:]
    w, h = 240, 240
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * stride:(y + 1) * stride])

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")


def ensure_sim_binary() -> Path:
    if SIM_BIN.exists():
        return SIM_BIN
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    src_dir = REPO_ROOT / "components" / "jetkvm_screen" / "tests" / "host_renderer"
    subprocess.run(
        ["cmake", "-S", str(src_dir), "-B", str(BUILD_DIR), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release", "-DJETKVM_BOARD_VARIANT=wifi"],
        check=True,
    )
    subprocess.run(
        ["cmake", "--build", str(BUILD_DIR), "--target", "jetkvm_mini_simulator"],
        check=True,
    )
    return SIM_BIN


class SimBackend:
    def __init__(self, bin_path: Path):
        self.lock = threading.Lock()
        self.frame_path = BUILD_DIR / "sim_frame.ppm"
        self.proc = subprocess.Popen(
            [str(bin_path)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        self.last_state = self.send("tick 50")

    def send(self, cmd: str) -> dict:
        with self.lock:
            assert self.proc.stdin and self.proc.stdout
            self.proc.stdin.write(cmd + "\n")
            self.proc.stdin.flush()
            line = self.proc.stdout.readline().strip()
            self.last_state = json.loads(line) if line else {}
            return self.last_state

    def frame_png(self) -> bytes:
        with self.lock:
            assert self.proc.stdin and self.proc.stdout
            self.proc.stdin.write(f"frame {self.frame_path}\n")
            self.proc.stdin.flush()
            self.proc.stdout.readline()
            return ppm_to_png(self.frame_path.read_bytes())


def main() -> int:
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    backend = SimBackend(ensure_sim_binary())

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            return

        def do_GET(self):
            if self.path == "/" or self.path.startswith("/?"):
                body = (UI_DIR / "index.html").read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.end_headers()
                self.wfile.write(body)
                return
            if self.path.startswith("/frame.png"):
                png = backend.frame_png()
                self.send_response(200)
                self.send_header("Content-Type", "image/png")
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(png)
                return
            if self.path == "/state":
                body = json.dumps(backend.last_state).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_error(404)

        def do_POST(self):
            if self.path != "/cmd":
                self.send_error(404)
                return
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length) if length > 0 else b"{}"
            payload = json.loads(raw.decode("utf-8"))
            cmd = str(payload.get("cmd", "")).strip()
            allowed = ("tap_top", "tap_bottom", "hold_bottom", "hold_top", "rotate", "scenario", "tick")
            if not cmd or cmd.split()[0] not in allowed:
                self.send_error(400)
                return
            state = backend.send(cmd)
            body = json.dumps(state).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)

    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"JetKVM Mini Two-Button Simulator running at http://127.0.0.1:{port}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
