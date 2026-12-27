#!/usr/bin/env python3
import hashlib
import http.server
import json
import os
import pathlib
import struct
import subprocess
import tempfile
import threading
import unittest
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "tools" / "ota_deploy.mjs"


def synthetic_image(version: bytes, sku: bytes, extra: bytes = b"") -> bytes:
    header = bytes([0xE9]) + bytes(23)
    segment = struct.pack("<II", 0x42000000, 320)
    app_desc = bytearray(256)
    struct.pack_into("<I", app_desc, 0, 0xABCD5432)
    app_desc[16:16 + len(version)] = version
    custom_desc = bytearray(64)
    struct.pack_into("<I", custom_desc, 0, 0x4B534B4A)
    custom_desc[4:4 + len(sku)] = sku
    return header + segment + bytes(app_desc) + bytes(custom_desc) + extra


class MockMiniServer:
    def __init__(self, initial_version: str, target_version: str, admissible: bool):
        self.version = initial_version
        self.target_version = target_version
        self.admissible = admissible
        self.uptime = 500
        self.update_api_url = "https://api.jetkvm.com"
        self.calls = []
        self.downloaded_sha256 = None
        parent = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, fmt, *args):
                pass

            def do_POST(self):
                length = int(self.headers.get("Content-Length", "0"))
                body = json.loads(self.rfile.read(length).decode("utf-8"))
                if self.path == "/api/rpc":
                    method = body["method"]
                    params = body.get("params") or {}
                    parent.calls.append((method, params))
                    result = None
                    if method == "getUpdateApiUrl":
                        result = parent.update_api_url
                    elif method == "setUpdateApiUrl":
                        parent.update_api_url = params["url"]
                        result = None
                    elif method == "getDeviceHealth":
                        result = {"uptimeSeconds": parent.uptime}
                    elif method == "getLocalVersion":
                        result = {"sku": "jetkvm-mini-ethernet", "systemVersion": parent.version}
                    elif method == "checkUpdateComponents":
                        with urllib.request.urlopen(f"{parent.update_api_url}/releases?systemVersion=99.0.0", timeout=5) as r:
                            meta = json.loads(r.read().decode("utf-8"))
                        result = {"systemUpdateAvailable": True, "remote": meta}
                    elif method == "tryUpdateComponents":
                        with urllib.request.urlopen(f"{parent.update_api_url}/releases?systemVersion=99.0.0", timeout=5) as r:
                            meta = json.loads(r.read().decode("utf-8"))
                        with urllib.request.urlopen(meta["systemUrl"], timeout=5) as r:
                            data = r.read()
                        parent.downloaded_sha256 = hashlib.sha256(data).hexdigest()
                        assert parent.downloaded_sha256 == meta["systemHash"]
                        parent.version = parent.target_version
                        parent.uptime = 5
                        result = None
                    elif method == "isUpdatePending":
                        result = False
                    resp = json.dumps({"jsonrpc": "2.0", "id": body["id"], "result": result}).encode("utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(resp)))
                    self.end_headers()
                    self.wfile.write(resp)
                    return

                if self.path == "/api/mcp":
                    free_psram = 6900000 if parent.admissible else 5888704
                    headroom = free_psram - 6029312
                    payload = {
                        "version": {"sku": "jetkvm-mini-ethernet", "systemVersion": parent.version},
                        "memory": {
                            "freePsram": free_psram,
                            "floorsOk": parent.admissible,
                            "webrtcPeerAllocated": False,
                            "webrtcPeerAdmissible": parent.admissible,
                            "webrtcPeerRequiredPsram": 6029312,
                            "webrtcPsramHeadroom": headroom,
                        },
                    }
                    resp = json.dumps({
                        "jsonrpc": "2.0",
                        "id": body["id"],
                        "result": {"content": [{"type": "text", "text": json.dumps(payload)}]},
                    }).encode("utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(resp)))
                    self.end_headers()
                    self.wfile.write(resp)
                    return

                self.send_response(404)
                self.end_headers()

        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.httpd.server_address[1]
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.thread.start()

    @property
    def url(self) -> str:
        return f"http://127.0.0.1:{self.port}"

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()


class OtaDeployTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.bench = pathlib.Path(self.tmp.name) / "bench.env"
        self.bench.write_text("JETKVM_URL=http://127.0.0.1\nJETKVM_SKU=jetkvm-mini-ethernet\n")

    def tearDown(self):
        self.tmp.cleanup()

    def run_deploy(self, image: pathlib.Path, url: str, extra=()):
        env = dict(os.environ, JETKVM_ADMIN_TOKEN="jk_test_dummy")
        return subprocess.run(
            ["node", str(SCRIPT), str(self.bench), f"--image={image}", f"--url={url}", "--timeout=15", *extra],
            capture_output=True,
            text=True,
            env=env,
        )

    def test_refuses_bench_instrumented_image_before_rpc(self):
        image = pathlib.Path(self.tmp.name) / "bench.bin"
        image.write_bytes(synthetic_image(b"0.5.27-gabcde", b"jetkvm-mini-ethernet", b"memoryOwners"))
        server = MockMiniServer("0.5.26-g0d04c", "0.5.27-gabcde", True)
        try:
            res = self.run_deploy(image, server.url)
            self.assertNotEqual(res.returncode, 0)
            self.assertIn("memoryOwners", res.stderr)
            self.assertEqual(server.calls, [])
        finally:
            server.close()

    def test_deploys_release_image_restores_url_and_passes_gate(self):
        image = pathlib.Path(self.tmp.name) / "release.bin"
        raw = synthetic_image(b"0.5.27-gabcde", b"jetkvm-mini-ethernet", b"clean-release")
        image.write_bytes(raw)
        server = MockMiniServer("0.5.26-g0d04c", "0.5.27-gabcde", True)
        try:
            res = self.run_deploy(image, server.url)
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(server.update_api_url, "https://api.jetkvm.com")
            self.assertEqual(server.downloaded_sha256, hashlib.sha256(raw).hexdigest())
            summary = json.loads(res.stdout)
            self.assertEqual(summary["systemVersion"], "0.5.27-gabcde")
            self.assertTrue(summary["webrtcPeerAdmissible"])
            self.assertGreater(summary["webrtcPsramHeadroom"], 0)
        finally:
            server.close()

    def test_fails_gate_when_post_boot_peer_inadmissible_and_still_restores_url(self):
        image = pathlib.Path(self.tmp.name) / "release.bin"
        image.write_bytes(synthetic_image(b"0.5.27-gabcde", b"jetkvm-mini-ethernet", b"clean-release"))
        server = MockMiniServer("0.5.26-g0d04c", "0.5.27-gabcde", False)
        try:
            res = self.run_deploy(image, server.url)
            self.assertNotEqual(res.returncode, 0)
            self.assertEqual(server.update_api_url, "https://api.jetkvm.com")
            self.assertIn("floorsOk", res.stderr)
        finally:
            server.close()


if __name__ == "__main__":
    unittest.main()
