#!/usr/bin/env python3
from __future__ import annotations

import argparse
import base64
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import gzip
import hashlib
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
import math
import mimetypes
import os
from pathlib import Path
import queue
import re
import secrets
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

HERE = Path(__file__).resolve().parent
UI_DIR = HERE / "ui"
KEYCHAIN_SERVICE = "com.corbet.jetkvm.commandcenter.apitoken"

MIME_OVERRIDES = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".mjs": "text/javascript; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".webmanifest": "application/manifest+json; charset=utf-8",
    ".svg": "image/svg+xml",
    ".webp": "image/webp",
    ".png": "image/png",
    ".txt": "text/plain; charset=utf-8",
}


def iso_now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _extract_token_or_op_ref(raw: str) -> str:
    trimmed = str(raw or "").strip()
    if not trimmed or trimmed.startswith("op://"):
        return trimmed
    m = re.search(r"\bjk_[A-Za-z0-9_-]{8,}\b", trimmed)
    return m.group(0) if m else trimmed


_OWN_READ_METHODS = {
    "getDeviceHealth", "getActivityState", "getAuditLedger", "getVideoState",
    "getUSBState", "getKeyDownState", "getKeyboardLedState", "getLocalVersion",
    "getDeviceID", "getKeyboardLayout", "getJigglerState", "getWakeOnLanDevices",
    "getNetworkState", "getWifiSettings", "getWifiAccessPoint", "getCloudState",
    "getDisplayRotation", "getBacklightSettings", "getUsbDebuggingState",
    "getLocalAccess", "getTailscaleOnlyAccess", "getDeviceCapabilities", "getForce1080p60Capture", "getOsServicesSettings",
    "listStorageFiles", "getStorageMount", "screenshot", "display_card",
    "host_status", "Read host status",
}


def _is_internal_daemon_agent(name: str) -> bool:
    trimmed = str(name or "").strip()
    if not trimmed:
        return False
    base = re.split(r"[/\s]", trimmed, maxsplit=1)[0]
    norm = base.lower().replace("-", "").replace("_", "")
    return norm in ("daemon", "jetkvmcommandcenter", "commandcenter", "jetkvmdeskhub", "deskhub")


def _is_background_actor(agent: str, token: str, action: str, is_input: bool, client: str = "") -> bool:
    if is_input:
        return False
    tok_daemon = _is_internal_daemon_agent(token) or _is_internal_daemon_agent(client)
    if token:
        if not tok_daemon:
            return False
        low_act = str(action or "").strip().lower()
        if low_act == "display_card" or low_act.startswith("updated desk hub"):
            return True
        return action in _OWN_READ_METHODS or tok_daemon
    if _is_internal_daemon_agent(agent):
        return True
    low_act = str(action or "").strip().lower()
    if low_act == "display_card" or low_act.startswith("updated desk hub"):
        return True
    return False


def _format_rate_bps(bps: object) -> str:
    try:
        raw = int(bps or 0)
    except Exception:
        raw = 0
    if raw <= 0:
        return "0 B/s"
    if raw < 1024:
        return f"{raw} B/s"
    if raw < 1024 * 1024:
        kb = raw / 1024.0
        return f"{kb:.1f} KB/s" if kb < 10.0 else f"{int(round(kb))} KB/s"
    mbps = (raw * 8.0) / 1_000_000.0
    return f"{mbps:.1f} Mbps" if mbps < 10.0 else f"{int(round(mbps))} Mbps"


def _format_reset_reason(raw: object) -> str:
    s = str(raw or "").strip().lower()
    if not s:
        return "Normal"
    if "power" in s:
        return "Power-on"
    if "sw" in s or "soft" in s:
        return "Software"
    if "wdt" in s or "watch" in s:
        return "Watchdog"
    if "brown" in s:
        return "Brownout"
    if "panic" in s:
        return "Panic"
    return s[:14]


def _throughput_bar_height(bps: int) -> int:
    if bps <= 0:
        return 10
    return min(100, max(14, int((math.log10(max(100, bps)) - 2.0) * 18.0) + 14))


def format_bytes(size: int) -> str:
    if size < 1024:
        return f"{size} B"
    units = ["KB", "MB", "GB", "TB"]
    val = float(size)
    for unit in units:
        val /= 1024.0
        if val < 1024.0 or unit == units[-1]:
            return f"{val:.1f} {unit}" if val < 100 else f"{int(round(val))} {unit}"
    return f"{size} B"


def extract_hardware_mac(hostname: str) -> str | None:
    lower = hostname.lower()
    if not lower.startswith("jetkvm-") or len(lower) < 19:
        return None
    hex_part = lower[7:19]
    if len(hex_part) != 12 or not all(c in "0123456789abcdef" for c in hex_part):
        return None
    upper = hex_part.upper()
    return ":".join(upper[i : i + 2] for i in range(0, 12, 2))


def parse_tailscale_status_json(raw: bytes | str) -> tuple[str, list[dict]]:
    decoded = json.loads(raw.decode("utf-8") if isinstance(raw, (bytes, bytearray)) else raw)
    suffix = decoded.get("MagicDNSSuffix") or "ts.net"
    peer_map = decoded.get("Peer") or {}
    normalized = []
    for peer in peer_map.values():
        raw_dns = (peer.get("DNSName") or "").strip(".")
        if not raw_dns:
            continue
        first_label = raw_dns.split(".")[0] if "." in raw_dns else raw_dns
        ips = peer.get("TailscaleIPs") or []
        ipv4 = next((ip for ip in ips if ":" not in ip), ips[0] if ips else "")
        normalized.append(
            {
                "hostName": peer.get("HostName") or first_label,
                "dnsName": raw_dns,
                "firstLabel": first_label,
                "os": peer.get("OS") or "",
                "ipv4": ipv4,
                "online": bool(peer.get("Online", False)),
                "curAddr": peer.get("CurAddr") or "",
                "relay": peer.get("Relay") or "",
            }
        )

    host_by_label = {p["firstLabel"].lower(): p for p in normalized}
    results = []
    for peer in normalized:
        lower_host = peer["hostName"].lower()
        lower_label = peer["firstLabel"].lower()
        is_kvm = (
            lower_host.startswith("jetkvm")
            or lower_label.endswith("-kvm")
            or lower_label.startswith("jetkvm")
        )
        if not is_kvm:
            continue
        base_slug = lower_label[:-4] if lower_label.endswith("-kvm") else lower_label
        paired = host_by_label.get(base_slug)
        mac = extract_hardware_mac(peer["hostName"])
        is_mini = lower_host.startswith("jetkvm-") or not peer["os"]

        if paired:
            friendly = paired["hostName"]
            os_lower = paired["os"].lower()
            name_lower = paired["hostName"].lower()
            if "mac" in os_lower or "darwin" in os_lower or "mac" in name_lower:
                default_screen = "mac"
                default_ssh = paired["dnsName"]
            elif any(k in name_lower for k in ("alexandria", "unraid", "nas")):
                default_screen = "unraid"
                default_ssh = f"root@{paired['dnsName']}"
            elif "windows" in os_lower:
                default_screen = "windows"
                default_ssh = paired["dnsName"]
            elif "pve" in name_lower or "proxmox" in name_lower:
                default_screen = "server"
                default_ssh = f"root@{paired['dnsName']}"
            else:
                default_screen = "linux"
                default_ssh = paired["dnsName"]
        else:
            friendly = " ".join(part.capitalize() for part in base_slug.split("-") if part)
            if "mac" in base_slug:
                default_screen = "mac"
            elif any(k in base_slug for k in ("alexandria", "unraid", "nas")):
                default_screen = "unraid"
            else:
                default_screen = "linux"
            default_ssh = ""

        results.append(
            {
                "id": lower_label,
                "defaultName": friendly or peer["firstLabel"],
                "host": peer["dnsName"],
                "ip": peer["ipv4"],
                "macAddress": mac,
                "model": "JetKVM Mini" if is_mini else "JetKVM",
                "online": peer["online"],
                "directAddr": peer["curAddr"] or None,
                "relayCode": peer["relay"] or None,
                "pairedSSHHost": default_ssh,
                "defaultScreen": default_screen,
                "magicDNSSuffix": suffix,
            }
        )

    results.sort(key=lambda item: (not item["online"], item["defaultName"].lower()))
    return suffix, results


def fetch_tailscale_status(fixture_path: str | None = None) -> tuple[str, list[dict]]:
    if fixture_path:
        return parse_tailscale_status_json(Path(fixture_path).read_bytes())

    candidates = [
        "/usr/local/bin/tailscale",
        "/opt/homebrew/bin/tailscale",
        "/Applications/Tailscale.app/Contents/MacOS/Tailscale",
        "/usr/bin/tailscale",
    ]
    for bin_path in candidates:
        if os.path.isfile(bin_path) and os.access(bin_path, os.X_OK):
            proc = subprocess.run(
                [bin_path, "status", "--json"],
                capture_output=True,
                timeout=6,
                check=False,
            )
            if proc.returncode == 0 and proc.stdout:
                return parse_tailscale_status_json(proc.stdout)

    sock_path = os.environ.get("TAILSCALE_SOCKET", "/var/run/tailscale/tailscaled.sock")
    if os.path.exists(sock_path):
        raw = _unix_socket_http_get(sock_path, "/localapi/v0/status")
        if raw:
            return parse_tailscale_status_json(raw)

    raise RuntimeError("Tailscale daemon unavailable")


def _unix_socket_http_get(sock_path: str, path: str) -> bytes:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.settimeout(4.0)
        sock.connect(sock_path)
        req = f"GET {path} HTTP/1.1\r\nHost: local-tailscaled.sock\r\nConnection: close\r\n\r\n"
        sock.sendall(req.encode("ascii"))
        chunks = []
        while True:
            buf = sock.recv(16384)
            if not buf:
                break
            chunks.append(buf)
    data = b"".join(chunks)
    header_end = data.find(b"\r\n\r\n")
    if header_end == -1:
        return b""
    headers = data[:header_end].decode("iso-8859-1", errors="replace")
    if " 200 " not in headers.splitlines()[0]:
        return b""
    body = data[header_end + 4 :]
    if "transfer-encoding: chunked" in headers.lower():
        return _decode_chunked(body)
    return body


def _decode_chunked(raw: bytes) -> bytes:
    out = bytearray()
    pos = 0
    while pos < len(raw):
        line_end = raw.find(b"\r\n", pos)
        if line_end == -1:
            break
        size_hex = raw[pos:line_end].split(b";")[0].strip()
        if not size_hex:
            break
        size = int(size_hex, 16)
        if size == 0:
            break
        start = line_end + 2
        out.extend(raw[start : start + size])
        pos = start + size + 2
    return bytes(out)


class TokenVault:
    def __init__(self, state_dir: Path, use_macos_keychain: bool = False) -> None:
        self.state_dir = state_dir
        self.state_dir.mkdir(parents=True, exist_ok=True)
        self.tokens_path = self.state_dir / "tokens.json"
        self.use_macos_keychain = (
            use_macos_keychain
            and sys.platform == "darwin"
            and os.path.isfile("/usr/bin/security")
        )
        self._lock = threading.Lock()
        self._op_cache: dict[str, str] = {}
        self._kc_cache: dict[str, str] = {}
        self._kc_denied: set[str] = set()

    def _read_local_vault(self) -> dict[str, str]:
        if not self.tokens_path.is_file():
            return {}
        try:
            data = json.loads(self.tokens_path.read_text("utf-8"))
            return data if isinstance(data, dict) else {}
        except Exception:
            return {}

    def _write_local_vault(self, mapping: dict[str, str]) -> None:
        fd, tmp_name = tempfile.mkstemp(dir=str(self.state_dir), prefix=".tokens-")
        try:
            os.fchmod(fd, 0o600)
            with os.fdopen(fd, "w", encoding="utf-8") as fh:
                json.dump(mapping, fh, indent=2, sort_keys=True)
            os.replace(tmp_name, self.tokens_path)
            os.chmod(self.tokens_path, 0o600)
        except Exception:
            if os.path.exists(tmp_name):
                os.unlink(tmp_name)
            raise

    def _env_token(self, host: str, device_id: str) -> str | None:
        raw_map = os.environ.get("JETKVM_TOKENS_JSON", "").strip()
        if raw_map:
            try:
                parsed = json.loads(raw_map)
                if isinstance(parsed, dict):
                    hit = parsed.get(host) or parsed.get(host.lower()) or parsed.get(device_id)
                    if isinstance(hit, str) and hit.strip():
                        return hit.strip()
            except Exception:
                pass
        slug_env = re.sub(r"[^A-Z0-9]", "_", device_id.upper())
        host_env = re.sub(r"[^A-Z0-9]", "_", host.split(".")[0].upper())
        for key in (f"JETKVM_TOKEN_{slug_env}", f"JETKVM_TOKEN_{host_env}", "JETKVM_DEFAULT_TOKEN"):
            val = os.environ.get(key, "").strip()
            if val:
                return val
        return None

    def _read_keychain(self, host: str) -> str | None:
        if not self.use_macos_keychain:
            return None
        key = host.lower()
        with self._lock:
            if key in self._kc_cache:
                return self._kc_cache[key]
            if key in self._kc_denied:
                return None
        try:
            proc = subprocess.run(
                [
                    "/usr/bin/security",
                    "find-generic-password",
                    "-s",
                    KEYCHAIN_SERVICE,
                    "-a",
                    key,
                    "-w",
                ],
                capture_output=True,
                text=True,
                timeout=3,
                check=False,
            )
        except (subprocess.TimeoutExpired, OSError):
            with self._lock:
                self._kc_denied.add(key)
            return None
        if proc.returncode == 0:
            token = proc.stdout.strip()
            if token:
                with self._lock:
                    self._kc_cache[key] = token
                    self._kc_denied.discard(key)
                return token
        with self._lock:
            self._kc_denied.add(key)
        return None

    def _save_keychain(self, host: str, token: str) -> bool:
        if not self.use_macos_keychain:
            return False
        proc = subprocess.run(
            [
                "/usr/bin/security",
                "add-generic-password",
                "-U",
                "-s",
                KEYCHAIN_SERVICE,
                "-a",
                host.lower(),
                "-w",
                token,
            ],
            capture_output=True,
            timeout=4,
            check=False,
        )
        return proc.returncode == 0

    def _delete_keychain(self, host: str) -> None:
        if not self.use_macos_keychain:
            return
        subprocess.run(
            [
                "/usr/bin/security",
                "delete-generic-password",
                "-s",
                KEYCHAIN_SERVICE,
                "-a",
                host.lower(),
            ],
            capture_output=True,
            timeout=3,
            check=False,
        )

    def resolve_op_ref(self, ref: str) -> tuple[bool, str]:
        for bin_path in ("/opt/homebrew/bin/op", "/usr/local/bin/op", "/usr/bin/op"):
            if os.path.isfile(bin_path) and os.access(bin_path, os.X_OK):
                proc = subprocess.run(
                    [bin_path, "read", "--no-newline", ref],
                    capture_output=True,
                    text=True,
                    timeout=8,
                    check=False,
                )
                if proc.returncode == 0 and proc.stdout.strip():
                    val = proc.stdout.strip()
                    with self._lock:
                        self._op_cache[ref] = val
                    return True, val
                err = (proc.stderr or "op read failed").strip()
                return False, err
        return False, "1Password CLI (op) not installed"

    def token_meta(self, host: str, device_id: str, op_ref: str | None) -> tuple[bool, str | None]:
        if self._env_token(host, device_id):
            return True, "Environment"
        if op_ref:
            return True, "1Password"
        with self._lock:
            vault = self._read_local_vault()
            if vault.get(host.lower()):
                return True, "Local Vault"
        if self._read_keychain(host):
            return True, "Keychain"
        return False, None

    def active_token(self, host: str, device_id: str, op_ref: str | None) -> str | None:
        env_hit = self._env_token(host, device_id)
        if env_hit:
            return env_hit
        key = host.lower()
        with self._lock:
            if op_ref and op_ref in self._op_cache:
                return self._op_cache[op_ref]
            vault = self._read_local_vault()
            hit = vault.get(key)
            if hit:
                if op_ref:
                    self._op_cache[op_ref] = hit
                return hit
        if op_ref:
            ok, val = self.resolve_op_ref(op_ref)
            if ok:
                with self._lock:
                    vault = self._read_local_vault()
                    vault[key] = val
                    self._write_local_vault(vault)
                return val
        kc_hit = self._read_keychain(host)
        if kc_hit:
            return kc_hit
        return None

    def save_secret(self, host: str, token: str) -> tuple[bool, str]:
        cleaned = token.strip()
        if not cleaned:
            return False, "Empty token"
        key = host.lower()
        with self._lock:
            self._kc_cache.pop(key, None)
            self._kc_denied.discard(key)
        if self.use_macos_keychain and self._save_keychain(host, cleaned):
            with self._lock:
                self._kc_cache[key] = cleaned
            return True, "Keychain"
        with self._lock:
            vault = self._read_local_vault()
            vault[key] = cleaned
            self._write_local_vault(vault)
        return True, "Local Vault"

    def clear_secret(self, host: str, op_ref: str | None = None) -> None:
        self._delete_keychain(host)
        key = host.lower()
        with self._lock:
            self._kc_cache.pop(key, None)
            self._kc_denied.discard(key)
            if op_ref:
                self._op_cache.pop(op_ref, None)
            vault = self._read_local_vault()
            if key in vault:
                del vault[key]
                self._write_local_vault(vault)


CATEGORY_RPC_READS: dict[str, tuple[str, ...]] = {
    "general": (
        "getDeviceCapabilities",
        "getDeviceID",
        "getLocalVersion",
        "getAutoUpdateState",
        "getDevChannelState",
        "getUpdateApiUrl",
    ),
    "video": (
        "getVideoState",
        "getStreamQualityFactor",
        "getSupportedVideoCodecs",
        "getVideoCodecPreference",
        "getEDID",
        "getEDIDPresets",
        "getForce1080p60Capture",
        "getHostDisplayIdleMode",
        "getVideoSleepMode",
        "getAudioConfig",
        "getCameraState",
        "getMicrophoneState",
        "getOsServicesSettings",
    ),
    "mouse": (
        "getUsbDevices",
        "getJigglerState",
        "getJigglerConfig",
        "getTimezones",
    ),
    "keyboard": (
        "getKeyboardLayout",
        "getKeyboardLayouts",
        "getKeyboardTargetSystem",
        "getKeyboardLedState",
        "getKeyboardMacros",
    ),
    "media": (
        "getVirtualMediaState",
        "getStorageState",
        "getStorageSpace",
        "listStorageFiles",
        "getStorageDownloadState",
    ),
    "os-services": (
        "getVideoState",
        "getOsServicesSettings",
        "getStorageState",
    ),
    "hardware": (
        "getDisplayRotation",
        "getBacklightSettings",
        "getDisplaySchedule",
        "getDisplayScheduleTimezones",
        "getUsbEmulationState",
        "getUsbDevices",
        "getUsbConfig",
        "getWakeOnLanDevices",
        "getActiveExtension",
        "getATXState",
        "getDCPowerState",
        "getSerialSettings",
    ),
    "network": (
        "getNetworkState",
        "getNetworkSettings",
        "getMacAddressSettings",
        "getWifiSettings",
        "getWifiAccessPoint",
    ),
    "tailscale": (
        "getTailscaleStatus",
        "getTailscaleConfig",
        "getTailscaleControlURL",
        "getDeviceCapabilities",
    ),
    "mqtt": (
        "getMqttStatus",
        "getMqttSettings",
    ),
    "access": (
        "getTLSState",
        "getExtraHostnames",
        "getLocalAuthSessionTimeout",
        "getCloudState",
    ),
    "advanced": (
        "getDevChannelState",
        "getUpdateApiUrl",
        "getUsbEmulationState",
        "getUsbDebuggingState",
        "getVideoLogStatus",
        "getDevModeState",
        "getSSHKeyState",
        "getLocalLoopbackOnly",
        "getDefaultLogLevel",
    ),
}

ALLOWED_RPC_READ_METHODS: set[str] = {
    m for group in CATEGORY_RPC_READS.values() for m in group
} | {
    "getUpdateStatus",
    "checkUpdateComponents",
    "isUpdatePending",
    "getPublicIPAddresses",
    "scanWifiNetworks",
    "checkMountUrl",
    "testMqttConnection",
    "testTfCardOut",
    "getKeyboardLayoutData",
    "ping",
}

ALLOWED_RPC_WRITE_METHODS: set[str] = {
    "setAutoUpdateState",
    "tryUpdate",
    "tryUpdateComponents",
    "reboot",
    "factoryReset",
    "setStreamQualityFactor",
    "setVideoCodecPreference",
    "setEDID",
    "setForce1080p60Capture",
    "setHostDisplayIdleMode",
    "setVideoSleepMode",
    "setAudioConfig",
    "setUsbDevices",
    "setUsbDeviceState",
    "setUsbEmulationState",
    "setUsbConfig",
    "setJigglerState",
    "setJigglerConfig",
    "setKeyboardLayout",
    "setKeyboardTargetSystem",
    "setKeyboardMacros",
    "runKeyboardMacro",
    "mountWithHTTP",
    "mountWithStorage",
    "mountBuiltinInstaller",
    "unmountImage",
    "deleteStorageFile",
    "startStorageDownload",
    "downloadToStorage",
    "cancelStorageDownload",
    "formatStorage",
    "setOsServicesSettings",
    "guestUpdateStart",
    "guestFileDrop",
    "setDisplayRotation",
    "setBacklightSettings",
    "setDisplaySchedule",
    "setWakeOnLanDevices",
    "sendWOLMagicPacket",
    "setActiveExtension",
    "setATXPowerAction",
    "setDCPowerState",
    "setDCRestoreState",
    "setSerialSettings",
    "sendCustomCommand",
    "setNetworkSettings",
    "renewDHCPLease",
    "setMacAddressSettings",
    "setWifiBand",
    "saveWifiNetwork",
    "connectWifiNetwork",
    "removeWifiNetwork",
    "setWifiAccessPoint",
    "setTailscaleConfig",
    "setTailscaleControlURL",
    "setLocalAccess",
    "setTailscaleOnlyAccess",
    "logoutTailscale",
    "setMqttSettings",
    "setTLSState",
    "setExtraHostnames",
    "setLocalAuthSessionTimeout",
    "setCloudUrl",
    "deregisterDevice",
    "setDevChannelState",
    "setUpdateApiUrl",
    "setDevModeState",
    "setSSHKeyState",
    "setLocalLoopbackOnly",
    "setDefaultLogLevel",
    "wakeHost",
}


def sanitize_rpc_value(method: str, value: object) -> object:
    if method == "getMqttSettings" and isinstance(value, dict):
        cleaned = dict(value)
        has_pw = bool(cleaned.get("password"))
        cleaned["passwordConfigured"] = has_pw
        cleaned["password"] = ""
        return cleaned
    if method == "getTLSState" and isinstance(value, dict):
        cleaned = dict(value)
        cleaned["privateKeyConfigured"] = bool(cleaned.get("privateKey"))
        cleaned["privateKey"] = ""
        return cleaned
    return value


def _parse_device_display_card(root: object, fallback_title: str) -> dict | None:
    if not isinstance(root, dict):
        return None
    if root.get("available") is False:
        return None
    elapsed_sec = max(0, int(root.get("elapsed_sec") or root.get("elapsedSec") or 0))
    card = root.get("card") if isinstance(root.get("card"), dict) else (root if "available" not in root else None)
    if not isinstance(card, dict):
        return None
    raw_layout = str(card.get("layout") or "").strip()
    layout = raw_layout if (raw_layout and raw_layout != "none") else None
    mac_layouts = ("pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic")
    bambu_layouts = ("bambu_build_plate", "bambu_time_dial", "bambu_thermals", "bambu_spool_rack", "bambu_layer_stack", "bambu_job_ticket")
    unraid_layouts = ("unraid_array_bay", "unraid_container_wall", "unraid_airwaves", "unraid_load_rings", "unraid_topology", "unraid_strip_chart")
    is_mac = layout in mac_layouts
    is_bambu = layout in bambu_layouts
    is_unraid = layout in unraid_layouts
    is_homelab = is_bambu or is_unraid
    ttl_raw = int(card.get("ttl_sec") or card.get("ttlSec") or 0)
    age_raw = int(card.get("age_sec") or card.get("ageSec") or 0)
    ttl_sec = ttl_raw if ttl_raw > 0 else (900 if is_unraid else 45)
    age_sec = max(0, age_raw + elapsed_sec)
    title = str(card.get("title") or "").strip() or (fallback_title or layout or "Display Card")
    tag = str(card.get("tag") or "").strip() or "LIVE"
    tel = card.get("telemetry") if isinstance(card.get("telemetry"), dict) else None
    raw_val = str(card.get("value") or "").strip()
    if raw_val:
        value = raw_val
    elif tel is not None and not is_homelab and not tel.get("missing") and isinstance(tel.get("cpu"), (int, float)):
        value = f"{int(round(float(tel['cpu'])))}% CPU"
    else:
        value = "--"
    tone = max(1, min(5, int(card.get("tone") or 1)))
    bars = [int(x) for x in (card.get("bars") or []) if isinstance(x, (int, float))]
    rows = [r for r in (card.get("rows") or []) if isinstance(r, list) and len(r) >= 2]
    mode = "macface" if is_mac else ("bambuface" if is_bambu else ("unraidface" if is_unraid else "deskhub"))
    out: dict[str, object] = {
        "title": title,
        "tag": tag,
        "value": value,
        "tone": tone,
        "bars": bars,
        "rows": rows,
        "ttlSec": ttl_sec,
        "ageSec": age_sec,
        "mode": mode,
        "faceId": layout,
    }
    if layout:
        out["layout"] = layout
    if tel is not None:
        out["telemetry"] = tel
    return out


class JetKVMDeviceSession:
    """Serializes all HTTP/RPC/MCP calls per Mini to respect ESP32-P4 httpd queue depth 2."""

    def __init__(self, host: str, base_url: str) -> None:
        self.host = host
        self.base_url = base_url.rstrip("/")
        self._lock = threading.Lock()
        self._token_digest: str | None = None
        self._role: str | None = None
        self._firmware: str | None = None
        self._sku: str | None = None
        self._keyboard_layout: str | None = None
        self._lan_ip: str | None = None
        self._ipv6: str | None = None
        self._interface: str | None = None
        self._device_id: str | None = None
        self._mac: str | None = None
        self._wifi_connected = False
        self._wifi_ssid: str | None = None
        self._wifi_rssi: int | None = None
        self._hotspot_active = False
        self._hotspot_ssid: str | None = None
        self._hotspot_stations = 0
        self._cloud_connected = False
        self._cloud_domain: str | None = None
        self._display_rotation = "270"
        self._backlight_brightness = 35
        self._backlight_dim_after = 0
        self._backlight_off_after = 0
        self._usb_debugging = False
        self._tailscale_only = False
        self._jiggler_enabled = False
        self._wol_devices: list[dict] = []
        self._os_video_enabled_setting = False
        self._os_capture_display: str | None = None
        self._device_desk_card: dict | None = None
        self._host_cpu_pct: float | None = None
        self._host_mem_pct: int | None = None
        self._host_load_1m: float | None = None
        self._host_thermal_state: int | None = None
        self._host_on_ac: bool | None = None
        self._host_battery_pct: int | None = None
        self._host_session_locked: bool | None = None
        self._host_sensitive_context: bool | None = None
        self._media: list[dict] = []
        self._uptime_seconds: int | None = None
        self._reset_reason: str | None = None
        self._viewer_connected = False
        self._viewer_source: str | None = None
        self._viewer_peer: str | None = None
        self._viewer_connected_ms: int | None = None
        self._activity_fresh = False
        self._activity_confirmed_at: float | None = None
        self._live_agents: list[dict] = []
        self._last_agent_name: str | None = None
        self._last_model_name: str | None = None
        self._audit_card_available = False
        self._audit_chain_intact: bool | None = None
        self._audit_verified_lines: int | None = None
        self._audit_file_bytes: int | None = None
        self._net_tx_bps: int | None = None
        self._net_rx_bps: int | None = None
        self._supports_device_health: bool | None = None
        self._supports_activity_state: bool | None = None
        self._supports_tailscale_only_rpc: bool | None = None
        self._last_meta_refresh = 0.0
        self._last_display_card_refresh = 0.0
        self._last_host_status_refresh = 0.0
        self._widget_busy_until = 0.0
        self._last_no_signal_wake_at = 0.0

    def invalidate_static_cache(self) -> None:
        with self._lock:
            self._token_digest = None
            self._role = None
            self._last_meta_refresh = 0.0
            self._last_display_card_refresh = 0.0
            self._last_host_status_refresh = 0.0
            self._last_no_signal_wake_at = 0.0

    def _reset_cache_unlocked(self, digest: str) -> None:
        self._token_digest = digest
        self._role = None
        self._firmware = None
        self._sku = None
        self._keyboard_layout = None
        self._lan_ip = None
        self._ipv6 = None
        self._interface = None
        self._device_id = None
        self._mac = None
        self._wifi_connected = False
        self._wifi_ssid = None
        self._wifi_rssi = None
        self._hotspot_active = False
        self._hotspot_ssid = None
        self._hotspot_stations = 0
        self._cloud_connected = False
        self._cloud_domain = None
        self._display_rotation = "270"
        self._backlight_brightness = 35
        self._backlight_dim_after = 0
        self._backlight_off_after = 0
        self._usb_debugging = False
        self._tailscale_only = False
        self._jiggler_enabled = False
        self._wol_devices = []
        self._os_video_enabled_setting = False
        self._os_capture_display = None
        self._device_desk_card = None
        self._host_cpu_pct = None
        self._host_mem_pct = None
        self._host_load_1m = None
        self._host_thermal_state = None
        self._host_on_ac = None
        self._host_battery_pct = None
        self._host_session_locked = None
        self._host_sensitive_context = None
        self._last_display_card_refresh = 0.0
        self._last_host_status_refresh = 0.0
        self._media = []
        self._uptime_seconds = None
        self._reset_reason = None
        self._viewer_connected = False
        self._viewer_source = None
        self._viewer_peer = None
        self._viewer_connected_ms = None
        self._activity_fresh = False
        self._activity_confirmed_at = None
        self._live_agents = []
        self._last_agent_name = None
        self._last_model_name = None
        self._audit_card_available = False
        self._audit_chain_intact = None
        self._audit_verified_lines = None
        self._audit_file_bytes = None
        self._net_tx_bps = None
        self._net_rx_bps = None
        self._supports_device_health = None
        self._supports_activity_state = None
        self._supports_tailscale_only_rpc = None
        self._last_meta_refresh = 0.0

    def _http_request(
        self,
        method: str,
        path: str,
        token: str,
        json_body: dict | None = None,
        timeout: float = 11.0,
        extra_headers: dict[str, str] | None = None,
    ) -> tuple[int, dict[str, str], bytes, str | None]:
        url = f"{self.base_url}{path}"
        headers = {
            "Authorization": f"Bearer {token}",
            "User-Agent": "JetKVMCommandCenter/2.2 (WebUI)",
            "X-JetKVM-Agent": "jetkvm-command-center",
        }
        if extra_headers:
            headers.update(extra_headers)
        body_bytes = None
        if json_body is not None:
            headers["Content-Type"] = "application/json"
            body_bytes = json.dumps(json_body).encode("utf-8")
        req = urllib.request.Request(url, data=body_bytes, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                status = getattr(resp, "status", 200)
                resp_headers = {k.lower(): v for k, v in resp.headers.items()}
                return status, resp_headers, resp.read(), None
        except urllib.error.HTTPError as err:
            resp_headers = {k.lower(): v for k, v in (err.headers.items() if err.headers else [])}
            raw = err.read() if err.fp else b""
            return err.code, resp_headers, raw, None
        except Exception as exc:
            return 0, {}, b"", str(exc)

    def _call_rpc_unlocked(
        self, method: str, token: str, params: dict | None = None
    ) -> tuple[bool, object, dict | None]:
        payload: dict[str, object] = {"jsonrpc": "2.0", "id": 1, "method": method}
        if params is not None:
            payload["params"] = params
        status, _, raw, net_err = self._http_request("POST", "/api/rpc", token, payload)
        if status == 0:
            return False, None, {"httpStatus": 0, "rpcCode": None, "message": net_err or "Unreachable"}
        parsed = None
        if raw:
            try:
                parsed = json.loads(raw.decode("utf-8", errors="replace"))
            except Exception:
                parsed = None
        if isinstance(parsed, dict) and isinstance(parsed.get("error"), dict):
            err_obj = parsed["error"]
            msg = err_obj.get("data") or err_obj.get("message") or f"HTTP {status}"
            return False, None, {"httpStatus": status, "rpcCode": err_obj.get("code"), "message": str(msg)}
        if status >= 400:
            return False, None, {"httpStatus": status, "rpcCode": None, "message": f"HTTP {status}"}
        result = parsed.get("result") if isinstance(parsed, dict) else None
        return True, result, None

    def _fetch_screenshot_unlocked(
        self, token: str, region: tuple[int, int, int, int] | None = None, allow_busy_retry: bool = False
    ) -> tuple[bool, str, dict | None]:
        path = "/api/screenshot"
        if region is not None:
            x, y, w, h = region
            path = f"/api/screenshot?region={max(0, x)},{max(0, y)},{max(32, w)},{max(32, h)}"
        attempts = 2 if allow_busy_retry else 1
        while attempts > 0:
            attempts -= 1
            status, headers, raw, net_err = self._http_request("GET", path, token)
            if status == 0:
                return False, "", {"httpStatus": 0, "rpcCode": None, "message": net_err or "Unreachable"}
            ctype = headers.get("content-type", "").lower()
            if status == 200 and ("image/jpeg" in ctype or (len(raw) > 4 and raw[0] == 0xFF and raw[1] == 0xD8)):
                b64 = base64.b64encode(raw).decode("ascii")
                return True, f"data:image/jpeg;base64,{b64}", None
            rpc_code = None
            msg = f"HTTP {status}"
            if raw:
                try:
                    parsed = json.loads(raw.decode("utf-8", errors="replace"))
                    if isinstance(parsed, dict) and isinstance(parsed.get("error"), dict):
                        err_obj = parsed["error"]
                        rpc_code = err_obj.get("code")
                        msg = str(err_obj.get("data") or err_obj.get("message") or msg)
                except Exception:
                    pass
            lower_msg = msg.lower()
            retryable_503 = (
                "retry-after" in {k.lower() for k in headers}
                or any(tok in lower_msg for tok in ("busy", "wait", "place", "switching", "connects"))
            )
            if status == 503 and attempts > 0 and retryable_503:
                time.sleep(0.35)
                continue
            return False, "", {"httpStatus": status, "rpcCode": rpc_code, "message": msg}
        return False, "", {"httpStatus": 503, "rpcCode": None, "message": "Busy"}

    def _detect_role_unlocked(self, token: str) -> str | None:
        payload = {"jsonrpc": "2.0", "id": 1, "method": "tools/list"}
        status, _, raw, _ = self._http_request("POST", "/api/mcp", token, payload)
        if status != 200 or not raw:
            return None
        try:
            parsed = json.loads(raw.decode("utf-8", errors="replace"))
            tools = ((parsed.get("result") or {}).get("tools")) or []
            names = {t.get("name") for t in tools if isinstance(t, dict)}
            if "call_method" in names:
                return "Admin"
            if "press_key" in names:
                return "Control"
            if "screenshot" in names:
                return "View"
        except Exception:
            return None
        return None

    def _call_mcp_tool_unlocked(self, name: str, arguments: dict, token: str) -> dict:
        payload = {
            "jsonrpc": "2.0",
            "id": 1,
            "method": "tools/call",
            "params": {"name": name, "arguments": arguments},
        }
        status, _, raw, net_err = self._http_request("POST", "/api/mcp", token, payload)
        if status == 0:
            return {"ok": False, "message": net_err or "Unreachable", "shot": None}
        try:
            parsed = json.loads(raw.decode("utf-8", errors="replace"))
        except Exception:
            return {"ok": False, "message": f"HTTP {status}", "shot": None}
        if isinstance(parsed.get("error"), dict):
            return {"ok": False, "message": str(parsed["error"].get("message") or f"HTTP {status}"), "shot": None}
        result = parsed.get("result")
        if not isinstance(result, dict):
            return {"ok": False, "message": "Empty response", "shot": None}
        is_error = bool(result.get("isError", False))
        content = result.get("content") or []
        text_part = next((c.get("text") for c in content if isinstance(c, dict) and c.get("type") == "text"), None)
        img_part = next((c.get("data") for c in content if isinstance(c, dict) and c.get("type") == "image"), None)
        shot_url = f"data:image/jpeg;base64,{img_part}" if img_part else None
        if is_error:
            return {"ok": False, "message": str(text_part or "Action refused by JetKVM"), "shot": None}
        return {"ok": True, "message": str(text_part or "Completed"), "shot": shot_url}

    @staticmethod
    def _apply_error(err: dict, snap: dict) -> None:
        http_status = err.get("httpStatus", 0)
        rpc_code = err.get("rpcCode")
        msg = str(err.get("message") or "")
        if http_status == 401 or rpc_code == -32001:
            snap["fault"] = "Token invalid"
            snap["authError"] = msg
        elif http_status == 403 or rpc_code in (-32004, -32002):
            snap["fault"] = "API off"
            snap["authError"] = msg
        elif http_status == 503:
            lower = msg.lower()
            if any(w in lower for w in ("busy", "wait", "place")):
                snap["fault"] = "Busy"
            else:
                snap["fault"] = "No HDMI"
        elif http_status == 0:
            snap["fault"] = "Offline"
        else:
            snap["fault"] = "No HDMI"

    def _fetch_storage_media_unlocked(self, token: str) -> list[dict]:
        mounted_name = None
        ok_vm, vm_val, _ = self._call_rpc_unlocked("getVirtualMediaState", token)
        if ok_vm and isinstance(vm_val, dict):
            mounted_name = vm_val.get("filename") or vm_val.get("url")
        ok_list, list_val, _ = self._call_rpc_unlocked("listStorageFiles", token)
        if not ok_list or not isinstance(list_val, dict) or not isinstance(list_val.get("files"), list):
            if mounted_name:
                return [
                    {
                        "id": mounted_name,
                        "filename": mounted_name,
                        "size": "Mounted",
                        "source": "Virtual Media",
                        "mounted": True,
                    }
                ]
            return []
        items = []
        for entry in list_val["files"]:
            if not isinstance(entry, dict) or not entry.get("filename"):
                continue
            fname = str(entry["filename"])
            size_bytes = int(entry.get("size") or 0)
            items.append(
                {
                    "id": fname,
                    "filename": fname,
                    "size": format_bytes(size_bytes),
                    "source": "TF Card",
                    "mounted": mounted_name == fname,
                }
            )
        return items

    def poll(self, token: str, include_screenshot: bool, force_metadata: bool = False) -> dict:
        with self._lock:
            digest = hashlib.sha256(token.encode("utf-8")).hexdigest()
            if self._token_digest != digest:
                self._reset_cache_unlocked(digest)

            snap: dict[str, object] = {
                "latencyMs": None,
                "videoReady": False,
                "streamingViewers": 0,
                "resolutionLabel": None,
                "fps": None,
                "guestOS": None,
                "usbState": None,
                "guestClipboardReady": False,
                "guestTerminalReady": False,
                "osServicesConnected": False,
                "osServicesStatusReady": False,
                "osServicesVersion": None,
                "osServicesVideoActive": False,
                "osServicesAvailableDisplays": [],
                "screenshotDataURL": None,
                "screenshotCapturedAt": None,
                "fault": None,
                "authError": None,
            }

            ok_usb, usb_val, usb_err = self._call_rpc_unlocked("getUSBState", token)
            if not ok_usb and usb_err and usb_err.get("httpStatus") in (0, 401, 403):
                self._apply_error(usb_err, snap)
                return self._attach_cached_unlocked(snap)
            if ok_usb and isinstance(usb_val, str):
                snap["usbState"] = usb_val

            if self._supports_device_health is not False:
                ok_h, h_val, h_err = self._call_rpc_unlocked("getDeviceHealth", token)
                if ok_h and isinstance(h_val, dict):
                    self._supports_device_health = True
                    up = h_val.get("uptimeSeconds")
                    self._uptime_seconds = int(up) if isinstance(up, (int, float)) else None
                    rr = h_val.get("resetReason")
                    self._reset_reason = str(rr) if isinstance(rr, str) else None
                    rssi = h_val.get("wifiRssi")
                    if isinstance(rssi, (int, float)):
                        self._wifi_rssi = int(rssi)
                        self._wifi_connected = True
                elif h_err and h_err.get("rpcCode") == -32601:
                    self._supports_device_health = False

            if self._supports_activity_state is not False:
                ok_act, act_val, act_err = self._call_rpc_unlocked("getActivityState", token, {"lite": True})
                if ok_act and isinstance(act_val, dict):
                    self._supports_activity_state = True
                    v_obj = act_val.get("viewer")
                    if isinstance(v_obj, dict):
                        self._viewer_connected = bool(v_obj.get("connected", False))
                        v_src = str(v_obj.get("source") or "").strip()
                        self._viewer_source = v_src or None
                        v_peer = str(v_obj.get("peer") or "").strip()
                        self._viewer_peer = v_peer or None
                        v_ms = v_obj.get("connectedMs")
                        self._viewer_connected_ms = int(v_ms) if isinstance(v_ms, (int, float)) and v_ms > 0 else None
                    else:
                        self._viewer_connected = False
                        self._viewer_source = None
                        self._viewer_peer = None
                        self._viewer_connected_ms = None
                    la = act_val.get("lastAgent")
                    if isinstance(la, str) and la:
                        if _is_internal_daemon_agent(la):
                            self._last_agent_name = None
                            self._last_model_name = None
                        else:
                            self._last_agent_name = la
                            lm = act_val.get("lastModel")
                            self._last_model_name = str(lm) if isinstance(lm, str) else None
                    net = act_val.get("network")
                    if isinstance(net, dict):
                        tx = net.get("txBps")
                        rx = net.get("rxBps")
                        self._net_tx_bps = int(tx) if isinstance(tx, (int, float)) else None
                        self._net_rx_bps = int(rx) if isinstance(rx, (int, float)) else None
                    sa = act_val.get("storageAudit")
                    if isinstance(sa, dict):
                        self._audit_card_available = bool(sa.get("cardAvailable", False))
                        fb = sa.get("fileBytes")
                        self._audit_file_bytes = int(fb) if isinstance(fb, (int, float)) else None
                    parsed_agents: list[dict] = []
                    for item in act_val.get("agents") or []:
                        if not isinstance(item, dict):
                            continue
                        ag = str(item.get("agent") or "")
                        tok_n = str(item.get("token") or "")
                        cli_n = str(item.get("client") or "")
                        act_n = str(item.get("action") or "")
                        is_inp = bool(item.get("input", False))
                        if _is_background_actor(ag, tok_n, act_n, is_inp, cli_n):
                            continue
                        name = ag or tok_n
                        if not name:
                            continue
                        parsed_agents.append(
                            {
                                "agent": name,
                                "model": str(item.get("model") or ""),
                                "role": str(item.get("role") or "View"),
                                "action": act_n,
                                "inFlight": bool(item.get("inFlight", False)),
                                "isInput": is_inp,
                            }
                        )
                    self._live_agents = parsed_agents
                    self._activity_fresh = True
                    self._activity_confirmed_at = time.time()
                else:
                    if act_err and act_err.get("rpcCode") == -32601:
                        self._supports_activity_state = False
                    self._activity_fresh = False
                    self._viewer_connected = False
                    self._viewer_source = None
                    self._viewer_peer = None
                    self._viewer_connected_ms = None
                    self._live_agents = []

            skip_wake_shot = (not force_metadata) and ((time.monotonic() - self._last_no_signal_wake_at) < 22.0)
            shot_ok = False
            shot_err = None
            if include_screenshot and not skip_wake_shot:
                t0 = time.monotonic()
                ok, data_url, err = self._fetch_screenshot_unlocked(token, allow_busy_retry=True)
                snap["latencyMs"] = max(1, int(round((time.monotonic() - t0) * 1000)))
                if ok:
                    self._last_no_signal_wake_at = 0.0
                    snap["screenshotDataURL"] = data_url
                    snap["screenshotCapturedAt"] = time.time()
                    shot_ok = True
                else:
                    shot_err = err
                    if err and err.get("httpStatus") == 503 and "no picture" in str(err.get("message") or "").lower():
                        self._last_no_signal_wake_at = time.monotonic()
                    if err and err.get("httpStatus") in (0, 401, 403):
                        self._apply_error(err, snap)
                        return self._attach_cached_unlocked(snap)

            t1 = time.monotonic()
            ok_vid, vid_val, vid_err = self._call_rpc_unlocked("getVideoState", token)
            snap["latencyMs"] = max(1, int(round((time.monotonic() - t1) * 1000)))
            if not ok_vid:
                if not shot_ok and vid_err:
                    self._apply_error(vid_err, snap)
                    return self._attach_cached_unlocked(snap)
            elif isinstance(vid_val, dict):
                ready = bool(vid_val.get("ready", False))
                snap["videoReady"] = ready or shot_ok
                snap["streamingViewers"] = int(vid_val.get("streaming") or 0)
                w = int(vid_val.get("width") or 0)
                h = int(vid_val.get("height") or 0)
                if w > 0 and h > 0:
                    snap["resolutionLabel"] = f"{w} × {h}"
                fps_val = vid_val.get("fps")
                if isinstance(fps_val, (int, float)) and fps_val > 0:
                    snap["fps"] = int(round(fps_val))
                guest = vid_val.get("guestClipboard")
                if isinstance(guest, dict):
                    g_os = guest.get("os")
                    if isinstance(g_os, str) and g_os != "unknown":
                        snap["guestOS"] = g_os
                    snap["guestClipboardReady"] = bool(guest.get("read")) or bool(guest.get("write"))
                snap["guestTerminalReady"] = bool(vid_val.get("guestTerminal", False))
                os_obj = vid_val.get("osServices")
                if isinstance(os_obj, dict):
                    snap["osServicesConnected"] = bool(os_obj.get("connected", False))
                    snap["osServicesStatusReady"] = bool(os_obj.get("status", False))
                    snap["osServicesVideoActive"] = bool(os_obj.get("video", False))
                    sender = os_obj.get("sender")
                    if isinstance(sender, dict):
                        snap["osServicesVersion"] = sender.get("version")
                        displays = sender.get("displays")
                        if isinstance(displays, list):
                            snap["osServicesAvailableDisplays"] = [str(x) for x in displays]
                if not ready and not shot_ok:
                    snap["fault"] = "No HDMI"

            if include_screenshot and not shot_ok and (snap.get("videoReady") or snap.get("osServicesVideoActive")):
                ok_retry, retry_url, _ = self._fetch_screenshot_unlocked(token, allow_busy_retry=True)
                if ok_retry:
                    self._last_no_signal_wake_at = 0.0
                    snap["screenshotDataURL"] = retry_url
                    snap["screenshotCapturedAt"] = time.time()
                    snap["fault"] = None
                    shot_err = None
                    shot_ok = True

            if not shot_ok and shot_err and not (snap.get("videoReady") and shot_err.get("httpStatus") == 503):
                self._apply_error(shot_err, snap)

            now = time.monotonic()
            if force_metadata or self._role is None or (now - self._last_meta_refresh) > 15.0:
                if self._role is None:
                    self._role = self._detect_role_unlocked(token)
                if force_metadata or self._firmware is None:
                    ok_v, ver_val, _ = self._call_rpc_unlocked("getLocalVersion", token)
                    if ok_v and isinstance(ver_val, dict):
                        fw = ver_val.get("appVersion") or ver_val.get("systemVersion")
                        if fw != self._firmware:
                            self._supports_device_health = None
                            self._supports_activity_state = None
                            self._supports_tailscale_only_rpc = None
                        self._firmware = fw
                        self._sku = ver_val.get("sku")
                if self._device_id is None:
                    ok_id, id_val, _ = self._call_rpc_unlocked("getDeviceID", token)
                    if ok_id and isinstance(id_val, str):
                        self._device_id = id_val
                if self._keyboard_layout is None:
                    ok_lay, lay_val, _ = self._call_rpc_unlocked("getKeyboardLayout", token)
                    if ok_lay and isinstance(lay_val, str):
                        self._keyboard_layout = lay_val
                ok_jig, jig_val, _ = self._call_rpc_unlocked("getJigglerState", token)
                if ok_jig and isinstance(jig_val, bool):
                    self._jiggler_enabled = jig_val
                if self._role in ("Control", "Admin"):
                    ok_wol, wol_val, _ = self._call_rpc_unlocked("getWakeOnLanDevices", token)
                    if ok_wol and isinstance(wol_val, list):
                        self._wol_devices = [
                            {
                                "name": str(item["name"]),
                                "macAddress": str(item["macAddress"]),
                                "broadcastIP": item.get("broadcastIP"),
                            }
                            for item in wol_val
                            if isinstance(item, dict) and item.get("name") and item.get("macAddress")
                        ]
                if self._role == "Admin":
                    ok_net, net_val, _ = self._call_rpc_unlocked("getNetworkState", token)
                    if ok_net and isinstance(net_val, dict):
                        ipv4 = (
                            net_val.get("ipv4_address")
                            or ((net_val.get("ipv4_addresses") or [None])[0])
                            or net_val.get("ipv4")
                        )
                        if isinstance(ipv4, str) and ipv4:
                            self._lan_ip = ipv4
                        v6_arr = net_val.get("ipv6_addresses")
                        if isinstance(v6_arr, list) and v6_arr and isinstance(v6_arr[0], dict):
                            self._ipv6 = v6_arr[0].get("address") or None
                        else:
                            self._ipv6 = None
                        if net_val.get("interface_name"):
                            self._interface = str(net_val["interface_name"])
                        if net_val.get("mac_address"):
                            self._mac = str(net_val["mac_address"]).upper()
                    if self._sku == "jetkvm-mini-wireless":
                        ok_w, w_val, _ = self._call_rpc_unlocked("getWifiSettings", token)
                        if ok_w and isinstance(w_val, dict):
                            self._wifi_connected = bool(w_val.get("connected", False))
                            self._wifi_ssid = w_val.get("ssid")
                            rssi = w_val.get("rssi")
                            self._wifi_rssi = int(rssi) if isinstance(rssi, (int, float)) else None
                        ok_ap, ap_val, _ = self._call_rpc_unlocked("getWifiAccessPoint", token)
                        if ok_ap and isinstance(ap_val, dict):
                            self._hotspot_active = bool(ap_val.get("enabled")) and bool(ap_val.get("active"))
                            self._hotspot_ssid = ap_val.get("ssid")
                            self._hotspot_stations = int(ap_val.get("stations") or 0)
                    ok_c, c_val, _ = self._call_rpc_unlocked("getCloudState", token)
                    if ok_c and isinstance(c_val, dict):
                        self._cloud_connected = bool(c_val.get("connected", False))
                        self._cloud_domain = c_val.get("url")
                    ok_rot, rot_val, _ = self._call_rpc_unlocked("getDisplayRotation", token)
                    if ok_rot and isinstance(rot_val, dict) and rot_val.get("rotation") is not None:
                        self._display_rotation = str(rot_val["rotation"])
                    ok_bl, bl_val, _ = self._call_rpc_unlocked("getBacklightSettings", token)
                    if ok_bl and isinstance(bl_val, dict):
                        self._backlight_brightness = int(bl_val.get("max_brightness", 35))
                        self._backlight_dim_after = int(bl_val.get("dim_after", 0))
                        self._backlight_off_after = int(bl_val.get("off_after", 0))
                    ok_dbg, dbg_val, _ = self._call_rpc_unlocked("getUsbDebuggingState", token)
                    if ok_dbg and isinstance(dbg_val, dict):
                        self._usb_debugging = bool(dbg_val.get("active", dbg_val.get("enabled", False)))
                    if self._supports_tailscale_only_rpc is None:
                        ok_cap, cap_val, _ = self._call_rpc_unlocked("getDeviceCapabilities", token)
                        if ok_cap:
                            self._supports_tailscale_only_rpc = isinstance(cap_val, list) and "tailscale_only" in cap_val
                    if self._supports_tailscale_only_rpc is True:
                        ok_ts, ts_val, _ = self._call_rpc_unlocked("getTailscaleOnlyAccess", token)
                        if ok_ts and isinstance(ts_val, dict):
                            self._tailscale_only = bool(ts_val.get("enabled", False))
                    else:
                        self._tailscale_only = False
                    ok_os, os_val, _ = self._call_rpc_unlocked("getOsServicesSettings", token)
                    if ok_os and isinstance(os_val, dict):
                        self._os_video_enabled_setting = bool(os_val.get("video_enabled", False))
                        self._os_capture_display = os_val.get("capture_display")
                    if self._supports_activity_state is True:
                        ok_led, led_val, _ = self._call_rpc_unlocked("getAuditLedger", token, {"limit": 10})
                        if ok_led and isinstance(led_val, dict):
                            chain = led_val.get("chain")
                            if isinstance(chain, dict):
                                if isinstance(chain.get("chainIntact"), bool):
                                    self._audit_chain_intact = chain["chainIntact"]
                                vl = chain.get("verifiedLines")
                                self._audit_verified_lines = int(vl) if isinstance(vl, (int, float)) else None
                                if isinstance(chain.get("cardAvailable"), bool):
                                    self._audit_card_available = chain["cardAvailable"]
                self._media = self._fetch_storage_media_unlocked(token)
                self._last_meta_refresh = now

            if force_metadata or (now - self._last_display_card_refresh) > 12.0:
                card = self._fetch_display_card_unlocked(token)
                if card is not None:
                    self._device_desk_card = card
                self._last_display_card_refresh = now

            if snap.get("osServicesStatusReady"):
                if force_metadata or (now - self._last_host_status_refresh) > 30.0:
                    self._fetch_host_status_unlocked(token)
                    self._last_host_status_refresh = now
            else:
                self._host_cpu_pct = None
                self._host_mem_pct = None
                self._host_load_1m = None
                self._host_thermal_state = None
                self._host_on_ac = None
                self._host_battery_pct = None
                self._host_session_locked = None
                self._host_sensitive_context = None

            return self._attach_cached_unlocked(snap)

    def _fetch_display_card_unlocked(self, token: str) -> dict | None:
        status, _, raw, _ = self._http_request("GET", "/api/display/card", token, None, timeout=4.0)
        if status != 200 or not raw:
            return None
        try:
            body = json.loads(raw.decode("utf-8", errors="replace"))
        except Exception:
            return None
        if not isinstance(body, dict):
            return None
        return _parse_device_display_card(body, self.host)

    def _fetch_host_status_unlocked(self, token: str) -> None:
        status, _, raw, _ = self._http_request(
            "POST",
            "/api/mcp",
            token,
            {
                "jsonrpc": "2.0",
                "id": 2,
                "method": "tools/call",
                "params": {"name": "host_status", "arguments": {}},
            },
            timeout=6.0,
        )
        if status != 200 or not raw:
            return
        try:
            body = json.loads(raw.decode("utf-8", errors="replace"))
        except Exception:
            return
        if not isinstance(body, dict):
            return
        res = body.get("result")
        if not isinstance(res, dict):
            return
        content = res.get("content")
        if not isinstance(content, list) or not content or not isinstance(content[0], dict):
            return
        text = content[0].get("text")
        if not isinstance(text, str):
            return
        try:
            inner = json.loads(text)
        except Exception:
            return
        if not isinstance(inner, dict):
            return
        snap_obj = inner.get("snapshot") if isinstance(inner.get("snapshot"), dict) else inner
        cpu = snap_obj.get("cpuPct")
        if isinstance(cpu, (int, float)):
            self._host_cpu_pct = float(cpu)
        used = snap_obj.get("memUsedBytes")
        total = snap_obj.get("memTotalBytes")
        if isinstance(used, (int, float)) and isinstance(total, (int, float)) and total > 0:
            self._host_mem_pct = max(0, min(100, int(round(float(used) / float(total) * 100.0))))
        load1 = snap_obj.get("load1m")
        self._host_load_1m = float(load1) if isinstance(load1, (int, float)) else None
        thermal = snap_obj.get("thermal")
        if isinstance(thermal, dict) and isinstance(thermal.get("state"), (int, float)):
            self._host_thermal_state = int(thermal["state"])
        else:
            self._host_thermal_state = None
        power = snap_obj.get("power")
        if isinstance(power, dict):
            self._host_on_ac = power.get("onAc") if isinstance(power.get("onAc"), bool) else None
            bp = power.get("batteryPct")
            self._host_battery_pct = int(bp) if isinstance(bp, (int, float)) else None
        else:
            self._host_on_ac = None
            self._host_battery_pct = None
        sl = snap_obj.get("sessionLocked")
        self._host_session_locked = sl if isinstance(sl, bool) else None
        sc = snap_obj.get("sensitiveContext")
        self._host_sensitive_context = sc if isinstance(sc, bool) else None

    def _attach_cached_unlocked(self, snap: dict) -> dict:
        snap["tokenRole"] = self._role
        snap["firmware"] = self._firmware
        snap["sku"] = self._sku
        snap["deviceID"] = self._device_id
        snap["keyboardLayout"] = self._keyboard_layout
        snap["lanIP"] = self._lan_ip
        snap["ipv6Address"] = self._ipv6
        snap["networkInterface"] = self._interface
        snap["macAddress"] = self._mac
        snap["wifiConnected"] = self._wifi_connected
        snap["wifiSSID"] = self._wifi_ssid
        snap["wifiRSSI"] = self._wifi_rssi
        snap["wifiHotspotActive"] = self._hotspot_active
        snap["wifiHotspotSSID"] = self._hotspot_ssid
        snap["wifiHotspotStations"] = self._hotspot_stations
        snap["cloudConnected"] = self._cloud_connected
        snap["cloudDomain"] = self._cloud_domain
        snap["displayRotation"] = self._display_rotation
        snap["backlightBrightness"] = self._backlight_brightness
        snap["backlightDimAfter"] = self._backlight_dim_after
        snap["backlightOffAfter"] = self._backlight_off_after
        snap["usbDebuggingActive"] = self._usb_debugging
        snap["tailscaleOnlyEnabled"] = self._tailscale_only
        snap["jigglerEnabled"] = self._jiggler_enabled
        snap["wolDevices"] = list(self._wol_devices)
        snap["osServicesVideoEnabledSetting"] = self._os_video_enabled_setting
        snap["osServicesCaptureDisplay"] = self._os_capture_display
        snap["deskCard"] = dict(self._device_desk_card) if isinstance(self._device_desk_card, dict) else None
        snap["hostCpuPct"] = self._host_cpu_pct
        snap["hostMemPct"] = self._host_mem_pct
        snap["hostLoad1m"] = self._host_load_1m
        snap["hostThermalState"] = self._host_thermal_state
        snap["hostOnAc"] = self._host_on_ac
        snap["hostBatteryPct"] = self._host_battery_pct
        snap["hostSessionLocked"] = self._host_session_locked
        snap["hostSensitiveContext"] = self._host_sensitive_context
        snap["media"] = list(self._media)
        snap["uptimeSeconds"] = self._uptime_seconds
        snap["resetReason"] = self._reset_reason
        snap["viewerConnected"] = self._viewer_connected
        snap["viewerSource"] = self._viewer_source
        snap["viewerPeer"] = self._viewer_peer
        snap["viewerConnectedMs"] = self._viewer_connected_ms
        snap["activityFresh"] = self._activity_fresh
        snap["activityConfirmedAtMs"] = (
            int(self._activity_confirmed_at * 1000) if self._activity_confirmed_at else None
        )
        snap["liveAgents"] = list(self._live_agents)
        snap["lastAgentName"] = self._last_agent_name
        snap["lastModelName"] = self._last_model_name
        snap["auditCardAvailable"] = self._audit_card_available
        snap["auditChainIntact"] = self._audit_chain_intact
        snap["auditVerifiedLines"] = self._audit_verified_lines
        snap["auditFileBytes"] = self._audit_file_bytes
        snap["netTxBps"] = self._net_tx_bps
        snap["netRxBps"] = self._net_rx_bps
        return snap

    def press_shortcut(self, keys: str, token: str) -> dict:
        with self._lock:
            return self._call_mcp_tool_unlocked("press_key", {"keys": keys}, token)

    def type_text(self, text: str, token: str) -> dict:
        with self._lock:
            return self._call_mcp_tool_unlocked("type_text", {"text": text}, token)

    def wake_host(self, token: str) -> dict:
        with self._lock:
            res = self._call_mcp_tool_unlocked("power", {"action": "wake"}, token)
            if res["ok"]:
                return res
            ok, _, err = self._call_rpc_unlocked("wakeHost", token)
            if ok:
                return {"ok": True, "message": "Sent USB wake signal", "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "Wake failed"), "shot": None}

    def toggle_media(self, filename: str, mount: bool, token: str) -> dict:
        with self._lock:
            if mount:
                mode = "CDROM" if filename.lower().endswith(".iso") else "Disk"
                ok, _, err = self._call_rpc_unlocked(
                    "mountWithStorage", token, {"filename": filename, "mode": mode}
                )
            else:
                ok, _, err = self._call_rpc_unlocked("unmountImage", token)
            self._last_meta_refresh = 0.0
            self._last_no_signal_wake_at = 0.0
            if ok:
                return {"ok": True, "message": ("Mounted " if mount else "Ejected ") + filename, "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "Media action failed"), "shot": None}

    def set_display_rotation(self, rotation: str, token: str) -> dict:
        with self._lock:
            # rpc_display_settings.c requires double-nested params: {"params": {"rotation": "0"|"90"|"180"|"270"}}.
            ok, _, err = self._call_rpc_unlocked(
                "setDisplayRotation", token, {"params": {"rotation": rotation}}
            )
            if ok:
                self._display_rotation = rotation
                self._last_meta_refresh = 0.0
                return {"ok": True, "message": f"Rotated physical display to {rotation}°", "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "Rotation failed"), "shot": None}

    def set_backlight(self, brightness: int, token: str) -> dict:
        with self._lock:
            clamped = max(0, min(255, int(brightness)))
            inner = {
                "max_brightness": clamped,
                "dim_after": self._backlight_dim_after,
                "off_after": self._backlight_off_after,
            }
            ok, _, err = self._call_rpc_unlocked("setBacklightSettings", token, {"params": inner})
            if ok:
                self._backlight_brightness = clamped
                self._last_meta_refresh = 0.0
                msg = "Turned off physical display backlight" if clamped == 0 else f"Set physical display brightness to {clamped}/255"
                return {"ok": True, "message": msg, "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "Backlight update failed"), "shot": None}

    @staticmethod
    def clamp_desk_card_payload(card: dict, activate: bool = True) -> dict:
        title = str(card.get("title") or "").strip()[:24] or "Desk Hub"
        tag = str(card.get("tag") or "LIVE").strip()[:15] or "LIVE"
        value = str(card.get("value") or "").strip()[:18] or "--"
        try:
            tone = max(1, min(5, int(card.get("tone", 2))))
        except Exception:
            tone = 2
        raw_ttl = card.get("ttlSec", card.get("ttl_sec", 120))
        try:
            ttl_sec = max(5, min(3600, int(raw_ttl) if int(raw_ttl) > 0 else 120))
        except Exception:
            ttl_sec = 120
        raw_age = card.get("ageSec", card.get("age_sec", 0))
        try:
            age_sec = max(0, min(604800, int(raw_age)))
        except Exception:
            age_sec = 0
        raw_bars = card.get("bars") if isinstance(card.get("bars"), list) else []
        bars = []
        for b in raw_bars[-16:]:
            try:
                bars.append(max(0, min(100, int(b))))
            except Exception:
                pass
        raw_rows = card.get("rows") if isinstance(card.get("rows"), list) else []
        rows = []
        for pair in raw_rows[:3]:
            if isinstance(pair, (list, tuple)) and len(pair) >= 2:
                k = str(pair[0]).strip()[:12]
                v = str(pair[1]).strip()[:16]
                if k or v:
                    rows.append([k, v])
        payload = {
            "title": title,
            "tag": tag,
            "value": value,
            "tone": tone,
            "bars": bars,
            "rows": rows,
            "ttl_sec": ttl_sec,
            "age_sec": age_sec,
            "activate": bool(activate),
        }
        layout = str(card.get("layout") or "").strip().lower()
        mac_layouts = ("pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic")
        bambu_layouts = ("bambu_build_plate", "bambu_time_dial", "bambu_thermals", "bambu_spool_rack", "bambu_layer_stack", "bambu_job_ticket")
        unraid_layouts = ("unraid_array_bay", "unraid_container_wall", "unraid_airwaves", "unraid_load_rings", "unraid_topology", "unraid_strip_chart")
        if layout in mac_layouts:
            payload["layout"] = layout
            raw_tel = card.get("telemetry")
            if isinstance(raw_tel, dict):
                down_v = max(0.0, float(raw_tel.get("down", raw_tel.get("netDown", 0.0)) or 0.0))
                up_v = max(0.0, float(raw_tel.get("up", raw_tel.get("netUp", 0.0)) or 0.0))
                tel_out = {
                    "cpu": max(0.0, min(100.0, float(raw_tel.get("cpu", 0.0) or 0.0))),
                    "ram": max(0.0, min(100.0, float(raw_tel.get("ram", 0.0) or 0.0))),
                    "down": down_v,
                    "up": up_v,
                    "net": max(0.0, float(raw_tel.get("net", raw_tel.get("netTotal", down_v + up_v)) or 0.0)),
                    "agents": max(0, int(raw_tel.get("agents", 0) or 0)),
                    "calls": max(0, int(raw_tel.get("calls", raw_tel.get("mcpCalls", 0)) or 0)),
                }
                if "missing" in raw_tel:
                    tel_out["missing"] = bool(raw_tel.get("missing"))
                for src_k, dst_k in (("bound", "bound"), ("net_bound", "net_bound"), ("netBound", "net_bound"), ("agent_bound", "agent_bound"), ("agentBound", "agent_bound")):
                    if src_k in raw_tel and raw_tel.get(src_k) is not None:
                        tel_out[dst_k] = max(4.0, float(raw_tel.get(src_k) or 5.0))
                raw_hist = raw_tel.get("history")
                if isinstance(raw_hist, dict):
                    aliases = {"down": "netDown", "up": "netUp", "net": "netTotal", "agents": "mcp", "calls": "mcpCalls"}
                    tel_out["history"] = {
                        k: [float(v) for v in (raw_hist.get(k) or raw_hist.get(aliases.get(k, ""), []) or [])[-60:]]
                        for k in ("cpu", "ram", "down", "up", "net", "agents", "calls")
                    }
                payload["telemetry"] = tel_out
        elif layout in bambu_layouts or layout in unraid_layouts:
            payload["layout"] = layout
            raw_tel = card.get("telemetry")
            if isinstance(raw_tel, dict):
                payload["telemetry"] = dict(raw_tel)
        return payload

    def push_display_card(self, card: dict, activate: bool, token: str) -> dict:
        with self._lock:
            now_mono = time.monotonic()
            if not activate and now_mono < self._widget_busy_until:
                return {"ok": True, "deferred": True, "message": "Deferred background widget push while KVM is active", "shot": None}
            payload = self.clamp_desk_card_payload(card, activate=activate)
            card_headers = {"X-Display-Activate": "1" if activate else "0"}
            status, headers, raw, net_err = self._http_request(
                "POST", "/api/display/card", token, payload, timeout=8.0, extra_headers=card_headers
            )
            if status == 503:
                try:
                    retry_after = max(0.2, min(2.0, float(headers.get("retry-after", "0.35"))))
                except Exception:
                    retry_after = 0.35
                time.sleep(retry_after)
                status, headers, raw, net_err = self._http_request(
                    "POST", "/api/display/card", token, payload, timeout=8.0, extra_headers=card_headers
                )
            if status == 0:
                return {"ok": False, "message": net_err or "Unreachable", "shot": None}
            if status == 401:
                return {"ok": False, "message": "Invalid or expired API token", "shot": None}
            if status == 403:
                return {"ok": False, "message": "Insufficient token role — Control or Admin required", "shot": None}
            if 200 <= status <= 299:
                parsed_ok = None
                if raw:
                    try:
                        parsed_ok = json.loads(raw.decode("utf-8", errors="replace"))
                    except Exception:
                        parsed_ok = None
                if isinstance(parsed_ok, dict) and (parsed_ok.get("deferred") or parsed_ok.get("kvmBusy") or headers.get("x-kvm-busy")):
                    retry_ms = float(parsed_ok.get("retryAfterMs") or 5000.0)
                    self._widget_busy_until = time.monotonic() + min(30.0, max(2.0, retry_ms / 1000.0))
                    kvm_busy = bool(parsed_ok.get("kvmBusy") or headers.get("x-kvm-busy"))
                    reason = "while video stream is active" if (headers.get("x-display-throttled") and not kvm_busy) else "while KVM is active"
                    return {"ok": True, "deferred": True, "message": f'Deferred "{payload["title"]}" {reason}', "shot": None}
                self._widget_busy_until = 0.0
                return {"ok": True, "message": f'Pushed "{payload["title"]}" to physical display', "shot": None}
            err_msg = f"HTTP {status}"
            if raw:
                try:
                    parsed = json.loads(raw.decode("utf-8", errors="replace"))
                    if isinstance(parsed, dict) and parsed.get("error"):
                        err_msg = str(parsed["error"])
                except Exception:
                    pass
            return {"ok": False, "message": err_msg, "shot": None}

    def set_jiggler(self, enabled: bool, token: str) -> dict:
        with self._lock:
            ok, _, err = self._call_rpc_unlocked("setJigglerState", token, {"enabled": bool(enabled)})
            if ok:
                self._jiggler_enabled = bool(enabled)
                self._last_meta_refresh = 0.0
                return {
                    "ok": True,
                    "message": "Enabled USB mouse jiggler" if enabled else "Disabled USB mouse jiggler",
                    "shot": None,
                }
            return {"ok": False, "message": str((err or {}).get("message") or "Jiggler update failed"), "shot": None}

    def send_wol(self, mac_address: str, broadcast_ip: str | None, token: str) -> dict:
        with self._lock:
            params: dict[str, object] = {"macAddress": mac_address}
            if broadcast_ip:
                params["broadcastIP"] = broadcast_ip
            ok, _, err = self._call_rpc_unlocked("sendWOLMagicPacket", token, params)
            if ok:
                return {"ok": True, "message": f"Sent Wake-on-LAN magic packet to {mac_address}", "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "WOL failed"), "shot": None}

    def fetch_region_zoom(self, x: int, y: int, width: int, height: int, token: str) -> tuple[bool, str]:
        with self._lock:
            ok, data_url, err = self._fetch_screenshot_unlocked(token, (x, y, width, height))
            if ok:
                return True, data_url
            return False, str((err or {}).get("message") or "Region capture failed")

    def remote_click(self, x: int, y: int, right_click: bool, double_click: bool, token: str) -> dict:
        with self._lock:
            args: dict[str, object] = {
                "x": max(0, int(x)),
                "y": max(0, int(y)),
                "button": "right" if right_click else "left",
            }
            if double_click:
                args["double"] = True
            return self._call_mcp_tool_unlocked("click", args, token)

    def set_os_services_video(self, display_id: str | None, enabled: bool, token: str) -> dict:
        with self._lock:
            settings: dict[str, object] = {"video_enabled": bool(enabled)}
            if enabled and display_id is not None:
                settings["capture_display"] = display_id
            self._last_meta_refresh = 0.0
            self._last_no_signal_wake_at = 0.0
            ok, _, err = self._call_rpc_unlocked("setOsServicesSettings", token, {"settings": settings})
            if ok:
                self._os_video_enabled_setting = bool(enabled)
                if enabled and display_id is not None:
                    self._os_capture_display = display_id
                label = f"Display {display_id}" if display_id else "Automatic"
                msg = f"OS Services capture set to {label}" if enabled else "Switched video source to physical HDMI"
                return {"ok": True, "message": msg, "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "OS Services update failed"), "shot": None}

    def guest_terminal(self, command: str, token: str) -> tuple[bool, str]:
        with self._lock:
            payload = "" if not command else (command if command.endswith("\n") else command + "\n")
            res = self._call_mcp_tool_unlocked("terminal", {"input": payload}, token)
            return bool(res["ok"]), str(res["message"])

    def push_guest_clipboard(self, text: str, token: str) -> dict:
        with self._lock:
            ok, obj, err = self._call_rpc_unlocked("guestClipboardSet", token, {"text": text})
            if ok:
                st = obj.get("status", "ok") if isinstance(obj, dict) else "ok"
                if st == "ok":
                    return {
                        "ok": True,
                        "message": f"Copied {len(text)} chars to host clipboard via OS Services",
                        "shot": None,
                    }
                return {"ok": False, "message": f"Host clipboard returned {st}", "shot": None}
            return {"ok": False, "message": str((err or {}).get("message") or "Clipboard set failed"), "shot": None}

    def pull_guest_clipboard(self, token: str) -> tuple[bool, str]:
        with self._lock:
            ok, obj, err = self._call_rpc_unlocked("guestClipboardGet", token)
            if ok:
                if isinstance(obj, dict) and obj.get("status") == "ok" and isinstance(obj.get("text"), str):
                    return True, obj["text"]
                st = obj.get("status", "empty") if isinstance(obj, dict) else "empty"
                return False, f"Host clipboard is {st}"
            return False, str((err or {}).get("message") or "Clipboard read failed")

    def remote_drag(self, x1: int, y1: int, x2: int, y2: int, token: str) -> dict:
        with self._lock:
            cx1 = max(0, int(x1))
            cy1 = max(0, int(y1))
            cx2 = max(0, int(x2))
            cy2 = max(0, int(y2))
            bw = getattr(self, "_last_shot_width", None)
            bh = getattr(self, "_last_shot_height", None)
            if bw and bw > 0:
                cx1 = min(cx1, bw - 1)
                cx2 = min(cx2, bw - 1)
            if bh and bh > 0:
                cy1 = min(cy1, bh - 1)
                cy2 = min(cy2, bh - 1)
            args: dict[str, object] = {
                "from_x": cx1,
                "from_y": cy1,
                "to_x": cx2,
                "to_y": cy2,
            }
            return self._call_mcp_tool_unlocked("drag", args, token)

    def remote_scroll(
        self,
        x: int,
        y: int,
        dx: int = 0,
        dy: int = 0,
        token: str = "",
        direction: str | None = None,
        amount: int | None = None,
    ) -> dict:
        with self._lock:
            cx = max(0, int(x))
            cy = max(0, int(y))
            bw = getattr(self, "_last_shot_width", None)
            bh = getattr(self, "_last_shot_height", None)
            if bw and bw > 0:
                cx = min(cx, bw - 1)
            if bh and bh > 0:
                cy = min(cy, bh - 1)
            norm_dir = str(direction or "").strip().lower()
            if norm_dir in ("up", "down", "left", "right"):
                resolved_dir = norm_dir
                resolved_amount = max(1, min(30, int(amount if amount is not None else 3)))
            elif abs(int(dy)) >= abs(int(dx)) and int(dy) != 0:
                resolved_dir = "up" if int(dy) > 0 else "down"
                resolved_amount = max(1, min(30, abs(int(dy))))
            elif int(dx) != 0:
                resolved_dir = "right" if int(dx) > 0 else "left"
                resolved_amount = max(1, min(30, abs(int(dx))))
            else:
                return {"ok": False, "message": "Invalid scroll direction", "shot": None}
            args: dict[str, object] = {
                "x": cx,
                "y": cy,
                "direction": resolved_dir,
                "amount": resolved_amount,
            }
            return self._call_mcp_tool_unlocked("scroll", args, token)

    def _local_http_unlocked(
        self,
        method: str,
        path: str,
        json_body: dict | None = None,
        cookie: str | None = None,
        timeout: float = 10.0,
    ) -> tuple[int, dict[str, str], dict | None, str | None]:
        url = f"{self.base_url}{path}"
        headers: dict[str, str] = {"Origin": self.base_url}
        if cookie:
            headers["Cookie"] = cookie
        body_bytes = None
        if json_body is not None:
            headers["Content-Type"] = "application/json"
            body_bytes = json.dumps(json_body).encode("utf-8")
        req = urllib.request.Request(url, data=body_bytes, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                status = getattr(resp, "status", 200)
                hdrs = {k.lower(): v for k, v in resp.headers.items()}
                raw = resp.read()
        except urllib.error.HTTPError as err:
            status = err.code
            hdrs = {k.lower(): v for k, v in (err.headers.items() if err.headers else [])}
            raw = err.read() if err.fp else b""
        except Exception as exc:
            return 0, {}, None, str(exc)
        parsed = None
        if raw:
            try:
                obj = json.loads(raw.decode("utf-8", errors="replace"))
                if isinstance(obj, dict):
                    parsed = obj
            except Exception:
                parsed = None
        return status, hdrs, parsed, None

    def _probe_local_auth_unlocked(self) -> dict:
        st_code, _, st_obj, net_err = self._local_http_unlocked("GET", "/device/status", timeout=5.0)
        if st_code == 0:
            return {"reachable": False, "error": net_err or "Unreachable"}
        is_setup = bool((st_obj or {}).get("isSetup", True))
        if not is_setup:
            return {"reachable": True, "isSetup": False, "authMode": "unconfigured"}
        dev_code, _, dev_obj, _ = self._local_http_unlocked("GET", "/device", timeout=5.0)
        if dev_code == 401:
            return {"reachable": True, "isSetup": True, "authMode": "password"}
        if dev_code == 200 and isinstance(dev_obj, dict):
            mode = dev_obj.get("authMode")
            if mode in ("password", "noPassword"):
                return {"reachable": True, "isSetup": True, "authMode": mode}
            return {"reachable": True, "isSetup": True, "authMode": "noPassword"}
        return {"reachable": True, "isSetup": is_setup, "authMode": "unknown"}

    def manage_local_auth(
        self,
        op: str,
        mode: str = "password",
        password: str = "",
        old_password: str = "",
        new_password: str = "",
    ) -> dict:
        with self._lock:
            if op == "status":
                return {"ok": True, "localAuth": self._probe_local_auth_unlocked(), "message": "Loaded local auth state"}
            if op == "setup":
                auth_mode = "noPassword" if mode == "noPassword" else "password"
                payload: dict[str, object] = {"localAuthMode": auth_mode}
                if auth_mode == "password":
                    if not password:
                        return {"ok": False, "message": "Enter a local device password"}
                    payload["password"] = password
                code, _, err_obj, net_err = self._local_http_unlocked("POST", "/device/setup", payload)
                if 200 <= code < 300:
                    return {
                        "ok": True,
                        "localAuth": self._probe_local_auth_unlocked(),
                        "message": "Completed initial device setup",
                    }
                msg = (err_obj or {}).get("error") or net_err or f"HTTP {code}"
                return {"ok": False, "message": str(msg)}

            cookie_pair = None
            if op in ("update", "delete"):
                verify_pw = old_password if op == "update" else password
                if not verify_pw:
                    return {"ok": False, "message": "Enter current local password"}
                l_code, l_hdrs, l_obj, l_err = self._local_http_unlocked(
                    "POST", "/auth/login-local", {"password": verify_pw}
                )
                if not (200 <= l_code < 300):
                    msg = (l_obj or {}).get("error") or l_err or f"Login failed (HTTP {l_code})"
                    return {"ok": False, "message": str(msg)}
                set_cookie = l_hdrs.get("set-cookie") or ""
                cookie_pair = set_cookie.split(";", 1)[0].strip() if set_cookie else None

            if op == "create":
                if not password:
                    return {"ok": False, "message": "Enter a new local password"}
                code, _, obj, net_err = self._local_http_unlocked(
                    "POST", "/auth/password-local", {"password": password}
                )
                ok_msg = "Enabled local device password protection"
            elif op == "update":
                if not new_password:
                    return {"ok": False, "message": "Enter a new local password"}
                code, _, obj, net_err = self._local_http_unlocked(
                    "PUT",
                    "/auth/password-local",
                    {"oldPassword": old_password, "newPassword": new_password},
                    cookie=cookie_pair,
                )
                ok_msg = "Updated local device password"
            elif op == "delete":
                code, _, obj, net_err = self._local_http_unlocked(
                    "DELETE",
                    "/auth/local-password",
                    {"password": password},
                    cookie=cookie_pair,
                )
                ok_msg = "Disabled local device password protection"
            else:
                return {"ok": False, "message": f"Unsupported local auth operation: {op}"}

            if 200 <= code < 300:
                return {
                    "ok": True,
                    "localAuth": self._probe_local_auth_unlocked(),
                    "message": ok_msg,
                }
            msg = (obj or {}).get("error") or net_err or f"HTTP {code}"
            return {"ok": False, "message": str(msg)}

    def load_settings_category(self, category: str, token: str | None) -> dict:
        methods = CATEGORY_RPC_READS.get(category, ())
        values: dict[str, object] = {}
        errors: dict[str, str] = {}
        with self._lock:
            if category == "access":
                values["localAuth"] = self._probe_local_auth_unlocked()
            if not token:
                return {
                    "category": category,
                    "values": values,
                    "errors": {"auth": "Configure an API token in General settings to read on-device RPC settings."},
                }
            for method in methods:
                if method in ("getWifiSettings", "getWifiAccessPoint") and self._sku == "jetkvm-mini-ethernet":
                    continue
                ok, val, err = self._call_rpc_unlocked(method, token)
                if ok:
                    values[method] = sanitize_rpc_value(method, val)
                    self._sync_cached_from_rpc_unlocked(method, val)
                elif err:
                    errors[method] = str(err.get("message") or "Failed")
            if (
                category == "tailscale"
                and isinstance(values.get("getDeviceCapabilities"), list)
                and "tailscale_only" in values["getDeviceCapabilities"]
            ):
                ok_ts, ts_val, ts_err = self._call_rpc_unlocked("getTailscaleOnlyAccess", token)
                if ok_ts:
                    values["getTailscaleOnlyAccess"] = sanitize_rpc_value("getTailscaleOnlyAccess", ts_val)
                    self._sync_cached_from_rpc_unlocked("getTailscaleOnlyAccess", ts_val)
                elif ts_err:
                    errors["getTailscaleOnlyAccess"] = str(ts_err.get("message") or "Failed")
            return {"category": category, "values": values, "errors": errors}

    def _sync_cached_from_rpc_unlocked(self, method: str, val: object) -> None:
        if method == "getDisplayRotation" and isinstance(val, dict) and val.get("rotation") is not None:
            self._display_rotation = str(val["rotation"])
        elif method == "getBacklightSettings" and isinstance(val, dict):
            self._backlight_brightness = int(val.get("max_brightness", 35))
            self._backlight_dim_after = int(val.get("dim_after", 0))
            self._backlight_off_after = int(val.get("off_after", 0))
        elif method == "getJigglerState" and isinstance(val, bool):
            self._jiggler_enabled = val
        elif method == "getKeyboardLayout" and isinstance(val, str):
            self._keyboard_layout = val
        elif method == "getLocalAccess" and isinstance(val, dict) and isinstance(val.get("enabled"), bool):
            self._tailscale_only = not val["enabled"]
        elif method == "getTailscaleOnlyAccess" and isinstance(val, dict):
            self._tailscale_only = bool(val.get("enabled", False))
        elif method == "getWakeOnLanDevices" and isinstance(val, list):
            self._wol_devices = [
                {
                    "name": str(item["name"]),
                    "macAddress": str(item["macAddress"]),
                    "broadcastIP": item.get("broadcastIP"),
                }
                for item in val
                if isinstance(item, dict) and item.get("name") and item.get("macAddress")
            ]

    def invoke_allowed_rpc(self, method: str, params: dict | None, token: str) -> dict:
        is_read = method in ALLOWED_RPC_READ_METHODS
        is_write = method in ALLOWED_RPC_WRITE_METHODS
        if not is_read and not is_write:
            return {"ok": False, "result": None, "message": f"Method {method} is not permitted over /api/rpc"}
        with self._lock:
            timeout = 15.0 if method in ("getUpdateStatus", "checkUpdateComponents", "scanWifiNetworks", "testMqttConnection", "checkMountUrl") else 11.0
            payload: dict[str, object] = {"jsonrpc": "2.0", "id": 1, "method": method}
            if params is not None:
                payload["params"] = params
            status, _, raw, net_err = self._http_request("POST", "/api/rpc", token, payload, timeout=timeout)
            if status == 0:
                return {"ok": False, "result": None, "message": net_err or "Unreachable"}
            parsed = None
            if raw:
                try:
                    parsed = json.loads(raw.decode("utf-8", errors="replace"))
                except Exception:
                    parsed = None
            if isinstance(parsed, dict) and isinstance(parsed.get("error"), dict):
                err_obj = parsed["error"]
                msg = err_obj.get("data") or err_obj.get("message") or f"HTTP {status}"
                return {"ok": False, "result": None, "message": str(msg)}
            if status >= 400:
                return {"ok": False, "result": None, "message": f"HTTP {status}"}
            res_val = sanitize_rpc_value(method, parsed.get("result") if isinstance(parsed, dict) else None)
            if is_write:
                self._last_meta_refresh = 0.0
                self._last_no_signal_wake_at = 0.0
            else:
                self._sync_cached_from_rpc_unlocked(method, res_val)
            return {"ok": True, "result": res_val, "message": "Applied"}


class LiveFleetHub:
    def __init__(
        self,
        state_dir: Path,
        tailscale_fixture: str | None = None,
        use_macos_keychain: bool = False,
        start_background: bool = True,
    ) -> None:
        self.state_dir = state_dir
        self.state_dir.mkdir(parents=True, exist_ok=True)
        self.config_path = self.state_dir / "config.json"
        self.vault = TokenVault(state_dir, use_macos_keychain=use_macos_keychain)
        self.tailscale_fixture = tailscale_fixture

        self._lock = threading.RLock()
        self._refresh_lock = threading.Lock()
        self.tailnet_suffix = "ts.net"
        self.tailscale_error: str | None = None
        self.discovered: list[dict] = []
        self.manual_entries: list[dict] = []
        self.overrides: dict[str, dict] = {}
        self.poll_snapshots: dict[str, dict] = {}
        self.sessions: dict[str, JetKVMDeviceSession] = {}
        self.lcd_pages: dict[str, int] = {}
        self.desk_hub_cards: dict[str, dict] = {}
        self.desk_hub_connected: bool = False
        self.desk_hub_active_by_target: dict[str, dict] = {}
        self.desk_hub_label_by_url: dict[str, str] = {}
        self.active_desk_hub_url: str | None = None
        self.rtt_history_by_device: dict[str, list[int]] = {}
        self.mcp_history_by_device: dict[str, list[int]] = {}
        self.net_history_by_device: dict[str, list[int]] = {}
        self._last_interactive_action_at: dict[str, float] = {}
        self._last_bg_widget_push_at: dict[str, float] = {}
        self._pending_display_activation: set[str] = set()
        self._auto_healed_stale_displays: dict[str, str] = {}
        self.devices: list[dict] = []
        self.polling_paused = False

        self._subscribers: set[queue.Queue] = set()
        self._last_viewer_touch = 0.0
        self.action_token: str = secrets.token_urlsafe(24)
        self._idempotency: OrderedDict[str, tuple[str, dict]] = OrderedDict()
        self._idempotency_inflight: dict[str, tuple[threading.Event, str]] = {}
        self._stop_event = threading.Event()
        self._load_config()
        self._rebuild_projected()

        if start_background:
            self._thread = threading.Thread(target=self._poll_loop, name="jetkvm-poll", daemon=True)
            self._thread.start()

    def stop(self) -> None:
        self._stop_event.set()

    def _load_config(self) -> None:
        if not self.config_path.is_file():
            return
        try:
            raw = json.loads(self.config_path.read_text("utf-8"))
            if isinstance(raw, dict):
                self.overrides = raw.get("overrides") if isinstance(raw.get("overrides"), dict) else {}
                self.manual_entries = raw.get("manualEntries") if isinstance(raw.get("manualEntries"), list) else []
        except Exception:
            pass

    def _persist_config(self) -> None:
        payload = {"overrides": self.overrides, "manualEntries": self.manual_entries}
        fd, tmp_name = tempfile.mkstemp(dir=str(self.state_dir), prefix=".cfg-")
        try:
            os.fchmod(fd, 0o600)
            with os.fdopen(fd, "w", encoding="utf-8") as fh:
                json.dump(payload, fh, indent=2, sort_keys=True)
            os.replace(tmp_name, self.config_path)
        except Exception:
            if os.path.exists(tmp_name):
                os.unlink(tmp_name)

    def subscribe(self) -> queue.Queue:
        q: queue.Queue = queue.Queue(maxsize=16)
        was_idle = False
        with self._lock:
            was_idle = len(self._subscribers) == 0
            self._subscribers.add(q)
            self._last_viewer_touch = time.monotonic()
            q.put_nowait(("fleet", self.envelope()))
        if was_idle and not self.polling_paused:
            threading.Thread(
                target=self.refresh_now,
                kwargs={"include_screenshots": True, "force_metadata": True},
                daemon=True,
            ).start()
        return q

    def unsubscribe(self, q: queue.Queue) -> None:
        with self._lock:
            self._subscribers.discard(q)

    def touch_viewer(self) -> None:
        with self._lock:
            self._last_viewer_touch = time.monotonic()

    def has_active_viewers(self) -> bool:
        with self._lock:
            return len(self._subscribers) > 0 or (time.monotonic() - self._last_viewer_touch) < 12.0

    def _broadcast(self, event: str, payload: dict) -> None:
        with self._lock:
            dead = []
            for q in self._subscribers:
                try:
                    q.put_nowait((event, payload))
                except queue.Full:
                    try:
                        q.get_nowait()
                        q.put_nowait((event, payload))
                    except Exception:
                        dead.append(q)
            for q in dead:
                self._subscribers.discard(q)

    def envelope(self) -> dict:
        with self._lock:
            return {
                "tailnet": self.tailnet_suffix,
                "devices": list(self.devices),
                "pollingPaused": self.polling_paused,
                "tokenStoreName": "Keychain" if self.vault.use_macos_keychain else "Local Vault",
                "deskHubCards": dict(self.desk_hub_cards),
                "deskHubConnected": bool(self.desk_hub_connected),
            }

    def status_report(self) -> dict:
        with self._lock:
            checks = []
            total = len(self.devices)
            online_devs = [d for d in self.devices if d.get("fault") != "Offline"]
            authed = [
                d
                for d in online_devs
                if d.get("tokenConfigured") and d.get("fault") not in ("Needs token", "Token invalid", "API off")
            ]
            bad_auth = [d for d in online_devs if d.get("fault") in ("Token invalid", "API off")]
            needs_tok = [d for d in online_devs if not d.get("tokenConfigured") or d.get("fault") == "Needs token"]
            offline = [d for d in self.devices if d.get("fault") == "Offline"]

            if self.tailscale_error and not self.manual_entries:
                checks.append(
                    {
                        "id": "tailscale",
                        "level": "warn",
                        "says": "Tailscale daemon unavailable",
                        "why": f"Live discovery could not read tailscale status ({self.tailscale_error}).",
                        "action": "Start Tailscale on the server or add a KVM endpoint manually.",
                    }
                )
            elif total == 0:
                checks.append(
                    {
                        "id": "tailscale",
                        "level": "warn",
                        "says": f"Tailscale up · 0 KVMs on {self.tailnet_suffix}",
                        "why": "Connected to Tailscale, but no peers matched jetkvm* or *-kvm.",
                        "action": "Add a Tailscale KVM endpoint manually or connect a Mini to your tailnet.",
                    }
                )
            else:
                checks.append(
                    {
                        "id": "tailscale",
                        "level": "ok",
                        "says": f"Tailscale up · {len(online_devs)} of {total} KVMs online",
                    }
                )

            if bad_auth:
                names = ", ".join(d["name"] for d in bad_auth[:3])
                checks.append(
                    {
                        "id": "auth",
                        "level": "bad",
                        "says": f"{len(bad_auth)} KVM token error",
                        "why": f"Authentication rejected or API disabled on {names}.",
                        "action": "Open Settings on the affected KVM and paste a valid jk_… token.",
                    }
                )
            elif needs_tok:
                checks.append(
                    {
                        "id": "auth",
                        "level": "warn",
                        "says": f"{len(needs_tok)} of {len(online_devs)} KVMs await API token",
                        "why": "Bearer tokens are required to capture live screens and physical display telemetry.",
                        "action": "Select Connect token on each unauthenticated KVM.",
                    }
                )
            elif total > 0:
                checks.append(
                    {
                        "id": "auth",
                        "level": "ok",
                        "says": f"{len(authed)} authenticated in {'Keychain' if self.vault.use_macos_keychain else 'Local Vault'}",
                    }
                )

            if offline:
                names = ", ".join(d["name"] for d in offline[:3])
                checks.append(
                    {
                        "id": "fleet",
                        "level": "warn",
                        "says": f"{len(offline)} KVM offline",
                        "why": f"{names} did not answer on Tailscale.",
                        "action": "Verify power and Tailscale connectivity on the offline unit.",
                    }
                )
            elif total > 0:
                no_hdmi = [d for d in authed if d.get("fault") == "No HDMI"]
                if no_hdmi:
                    names = ", ".join(d["name"] for d in no_hdmi[:3])
                    checks.append(
                        {
                            "id": "fleet",
                            "level": "warn",
                            "says": f"{len(no_hdmi)} host without HDMI signal",
                            "why": f"{names} reported no active video signal.",
                            "action": "Send Wake USB or switch to OS Services display capture.",
                        }
                    )
                else:
                    checks.append({"id": "fleet", "level": "ok", "says": "All online KVMs nominal"})

            return {"checks": checks, "checked_at": iso_now()}

    def _poll_loop(self) -> None:
        self.refresh_tailscale_only()
        tick = 0
        while not self._stop_event.wait(4.5):
            tick += 1
            if self.has_active_viewers() and not self.polling_paused:
                self.refresh_now(include_screenshots=True, force_metadata=(tick % 6 == 0))
            elif tick % 4 == 0:
                self.refresh_tailscale_only()

    def refresh_tailscale_only(self) -> None:
        try:
            suffix, found = fetch_tailscale_status(self.tailscale_fixture)
            with self._lock:
                self.tailnet_suffix = suffix
                self.discovered = found
                self.tailscale_error = None
                self._rebuild_projected()
            self._broadcast("fleet", self.envelope())
        except Exception as exc:
            with self._lock:
                self.tailscale_error = str(exc)
                self._rebuild_projected()

    def _session_for(self, host: str, base_url: str) -> JetKVMDeviceSession:
        with self._lock:
            sess = self.sessions.get(host)
            if sess is None or sess.base_url != base_url.rstrip("/"):
                sess = JetKVMDeviceSession(host, base_url)
                self.sessions[host] = sess
            return sess

    def _candidate_desk_hub_urls(self) -> list[str]:
        env_url = os.environ.get("DESK_HUB_URL", "").strip().rstrip("/")
        if self.tailscale_fixture and not env_url:
            return []
        urls: list[str] = []
        if env_url:
            urls.append(env_url)
        if self.active_desk_hub_url and self.active_desk_hub_url not in urls:
            urls.append(self.active_desk_hub_url)
        if "http://127.0.0.1:8787" not in urls:
            urls.append("http://127.0.0.1:8787")
        suffix = self.tailnet_suffix.strip(".")
        if suffix and suffix != "ts.net":
            candidate = f"http://mac-mini.{suffix}:8787"
            if candidate not in urls:
                urls.append(candidate)
        if "http://mac-mini.dog-basilisk.ts.net:8787" not in urls:
            urls.append("http://mac-mini.dog-basilisk.ts.net:8787")
        return urls

    @staticmethod
    def _resolve_native_face_ttl(card_dict: dict | None, default_ttl: int = 45) -> int:
        if not isinstance(card_dict, dict):
            return max(45, default_ttl)
        raw_ttl = card_dict.get("ttlSec", card_dict.get("ttl_sec", 0))
        try:
            card_ttl = int(raw_ttl) if raw_ttl is not None else 0
        except (TypeError, ValueError):
            card_ttl = 0
        tel = card_dict.get("telemetry")
        tel_ttl = 0
        if isinstance(tel, dict):
            raw_tel_ttl = tel.get("ttl_sec", tel.get("ttlSec", 0))
            try:
                tel_ttl = int(raw_tel_ttl) if raw_tel_ttl is not None else 0
            except (TypeError, ValueError):
                tel_ttl = 0
        best = max(card_ttl, tel_ttl)
        return max(45, best if best > 0 else default_ttl)

    @staticmethod
    def _normalize_card_model(raw: dict, mode: str = "deskhub", face_id: str = "") -> dict | None:
        if not isinstance(raw, dict) or not raw.get("title") or raw.get("value") is None:
            return None
        clamped = JetKVMDeviceSession.clamp_desk_card_payload(raw, activate=False)
        layout = clamped.get("layout")
        if layout and layout.startswith("unraid_"):
            eff_mode = "unraidface"
        elif layout and layout.startswith("bambu_"):
            eff_mode = "bambuface"
        elif layout:
            eff_mode = "macface"
        else:
            eff_mode = mode
        eff_face = layout if layout else face_id
        out = {
            "title": clamped["title"],
            "tag": clamped["tag"],
            "value": clamped["value"],
            "tone": clamped["tone"],
            "bars": clamped["bars"],
            "rows": clamped["rows"],
            "ttlSec": clamped["ttl_sec"],
            "ageSec": clamped["age_sec"],
            "mode": eff_mode,
            "faceId": eff_face,
        }
        if layout:
            out["layout"] = layout
            if "telemetry" in clamped:
                out["telemetry"] = clamped["telemetry"]
        return out

    def _active_desk_hub_card(self, dev: dict) -> dict | None:
        ip = str(dev.get("ip") or "").lower().strip()
        if ip:
            hit = self.desk_hub_active_by_target.get(f"http://{ip}") or self.desk_hub_active_by_target.get(ip)
            if hit:
                return dict(hit)
        base = str(dev.get("baseURL") or "").lower().rstrip("/")
        if base and base in self.desk_hub_active_by_target:
            return dict(self.desk_hub_active_by_target[base])
        clean_name = str(dev.get("name") or "").lower().replace(" ", "").replace("-", "")
        hit = self.desk_hub_active_by_target.get(clean_name)
        return dict(hit) if hit else None

    @staticmethod
    def _format_compact_uptime(seconds: object) -> str:
        try:
            s = int(seconds or 0)
        except Exception:
            s = 0
        if s <= 0:
            return "--"
        days = s // 86400
        hours = (s % 86400) // 3600
        mins = (s % 3600) // 60
        if days > 0:
            return f"{days}d {hours}h"
        if hours > 0:
            return f"{hours}h {mins}m"
        return f"{max(1, mins)}m"

    def _resolve_live_data_point(self, point_id: str, dev: dict, snap: dict) -> dict | None:
        pid = str(point_id or "").strip()
        if not pid or pid == "none":
            return None
        parts = pid.split(":")
        if parts[0] == "dh" and len(parts) >= 3:
            face = ("array" if dev.get("screen") == "unraid" else "ram") if parts[1] == "auto" else parts[1]
            card = (self._active_desk_hub_card(dev) if parts[1] == "auto" else None) or self.desk_hub_cards.get(face)
            if not card:
                return {"label": face.capitalize(), "value": "--", "tone": 4, "bars": [], "sourceTitle": str(dev.get("name") or "Mini")}
            if parts[2] == "tag" and card.get("statusTag"):
                return {
                    "label": "AMS RH" if face == "spools" else "Status",
                    "value": str(card["statusTag"]),
                    "tone": int(card.get("tone", 2)),
                    "bars": list(card.get("bars") or []),
                    "sourceTitle": str(card.get("title") or dev.get("name") or "Mini"),
                }
            if parts[2] == "row" and len(parts) >= 4 and parts[3].isdigit():
                ridx = int(parts[3])
                rows = card.get("allRows") or card.get("rows") or []
                if 0 <= ridx < len(rows) and len(rows[ridx]) >= 2:
                    return {
                        "label": str(rows[ridx][0]),
                        "value": str(rows[ridx][1]),
                        "tone": int(card.get("tone", 2)),
                        "bars": list(card.get("bars") or []),
                        "sourceTitle": str(card.get("title") or dev.get("name") or "Mini"),
                    }
            return {
                "label": str(card.get("title") or face),
                "value": str(card.get("value") or "--"),
                "tone": int(card.get("tone", 2)),
                "bars": list(card.get("bars") or []),
                "sourceTitle": str(card.get("title") or dev.get("name") or "Mini"),
            }

        rtt_bars = list(snap.get("rttHistory") or dev.get("rttHistory") or [])
        mcp_bars = list(snap.get("mcpHistory") or dev.get("mcpHistory") or [])
        net_bars = list(snap.get("netHistory") or dev.get("netHistory") or [])
        tx_bps = int(snap.get("netTxBps") if snap.get("netTxBps") is not None else (dev.get("netTxBps") or 0))
        rx_bps = int(snap.get("netRxBps") if snap.get("netRxBps") is not None else (dev.get("netRxBps") or 0))
        field = parts[1] if len(parts) >= 2 else pid
        dev_name = str(dev.get("name") or "JetKVM Mini")
        if parts[0] == "host":
            if field == "cpu":
                cpu = snap.get("hostCpuPct") if snap.get("hostCpuPct") is not None else dev.get("hostCpuPct")
                val = f"{int(round(float(cpu)))}%" if isinstance(cpu, (int, float)) else "--"
                return {"label": "Host CPU", "value": val, "tone": 4 if (isinstance(cpu, (int, float)) and cpu >= 85) else 1, "bars": rtt_bars, "sourceTitle": dev_name}
            if field == "ram":
                ram = snap.get("hostMemPct") if snap.get("hostMemPct") is not None else dev.get("hostMemPct")
                val = f"{int(ram)}%" if isinstance(ram, (int, float)) else "--"
                return {"label": "Host RAM", "value": val, "tone": 4 if (isinstance(ram, (int, float)) and ram >= 90) else 1, "bars": rtt_bars, "sourceTitle": dev_name}
            if field == "load":
                load1 = snap.get("hostLoad1m") if snap.get("hostLoad1m") is not None else dev.get("hostLoad1m")
                val = f"{float(load1):.1f}" if isinstance(load1, (int, float)) else "--"
                return {"label": "Load 1m", "value": val, "tone": 2, "bars": rtt_bars, "sourceTitle": dev_name}
            if field == "lock":
                sens = snap.get("hostSensitiveContext") if "hostSensitiveContext" in snap else dev.get("hostSensitiveContext")
                locked = snap.get("hostSessionLocked") if "hostSessionLocked" in snap else dev.get("hostSessionLocked")
                val = "Secure input" if sens is True else ("Locked" if locked is True else ("Unlocked" if locked is False else "--"))
                return {"label": "Session", "value": val, "tone": 4 if (sens is True or locked is True) else 1, "bars": [], "sourceTitle": dev_name}
            return None
        if field == "res":
            res = str(snap.get("resolutionLabel") or dev.get("resolutionLabel") or "").strip() or "No HDMI"
            return {"label": "Video", "value": res, "tone": 2 if res not in ("No HDMI", "—") else 4, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "fps":
            fps = snap.get("fps") if snap.get("fps") is not None else dev.get("fps")
            return {"label": "FPS", "value": f"{fps} fps" if fps is not None else "--", "tone": 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "usb":
            u = str(snap.get("usbState") or dev.get("usbState") or "Unknown")
            ready = u.lower() == "configured"
            return {"label": "USB HID", "value": "HID ready" if ready else u, "tone": 1 if ready else 4, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "rtt":
            rtt = int(snap.get("latencyMs") or snap.get("latency") or dev.get("latency") or 0)
            return {"label": "Tailscale", "value": f"{rtt} ms" if rtt > 0 else "Direct", "tone": 4 if rtt >= 80 else 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "path":
            path = f"Relay {dev['relayCode']}".strip() if dev.get("relay") and dev.get("relayCode") else "Direct UDP"
            return {"label": "Path", "value": path, "tone": 4 if dev.get("relay") else 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "net":
            return {"label": "Traffic", "value": _format_rate_bps(tx_bps + rx_bps), "tone": 2, "bars": net_bars, "sourceTitle": dev_name}
        if field == "tx":
            return {"label": "TX Rate", "value": _format_rate_bps(tx_bps), "tone": 2, "bars": net_bars, "sourceTitle": dev_name}
        if field == "rx":
            return {"label": "RX Rate", "value": _format_rate_bps(rx_bps), "tone": 2, "bars": net_bars, "sourceTitle": dev_name}
        if field == "jiggler":
            on = bool(snap.get("jigglerEnabled") if "jigglerEnabled" in snap else dev.get("jigglerEnabled"))
            return {"label": "Jiggler", "value": "Active" if on else "Off", "tone": 1 if on else 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "os":
            conn = bool(snap.get("osServicesConnected") if "osServicesConnected" in snap else dev.get("osServicesConnected"))
            ver = str(snap.get("osServicesVersion") or dev.get("osServicesVersion") or "On")
            return {"label": "OS Svc", "value": f"v{ver}"[:16] if conn else "Off", "tone": 1 if conn else 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "media":
            items = snap.get("media") if "media" in snap else (dev.get("media") or [])
            mounted = next((m for m in items if isinstance(m, dict) and m.get("mounted")), None)
            if mounted:
                return {"label": "Media", "value": str(mounted.get("filename") or "Mounted")[:16], "tone": 3, "bars": [], "sourceTitle": dev_name}
            return {"label": "Media", "value": f"{len(items)} on SD" if items else "None", "tone": 2, "bars": [], "sourceTitle": dev_name}
        if field == "display":
            bl = int(snap.get("backlightBrightness") if snap.get("backlightBrightness") is not None else (dev.get("backlightBrightness") if dev.get("backlightBrightness") is not None else 35))
            rot = str(snap.get("displayRotation") or dev.get("displayRotation") or "270")
            bl_str = "Off" if bl == 0 else f"BL {bl}"
            return {"label": "Display", "value": f"{bl_str} · {rot}°", "tone": 2, "bars": [], "sourceTitle": dev_name}
        if field == "reset":
            return {"label": "Boot", "value": _format_reset_reason(snap.get("resetReason") or dev.get("resetReason")), "tone": 1, "bars": [], "sourceTitle": dev_name}
        if field == "lan":
            return {"label": "LAN IP", "value": str(snap.get("lanIP") or dev.get("lanIP") or dev.get("ip") or "--"), "tone": 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "tsip":
            return {"label": "Tailnet", "value": str(dev.get("ip") or "--"), "tone": 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "wifi":
            if snap.get("wifiConnected") or dev.get("wifiConnected"):
                ssid = str(snap.get("wifiSSID") or dev.get("wifiSSID") or "Wi-Fi")
                rssi = snap.get("wifiRSSI") if snap.get("wifiRSSI") is not None else dev.get("wifiRSSI")
                suffix = f" {rssi}dB" if rssi is not None else ""
                return {"label": "Wi-Fi", "value": f"{ssid}{suffix}", "tone": 1, "bars": rtt_bars, "sourceTitle": dev_name}
            iface = str(snap.get("networkInterface") or dev.get("networkInterface") or "Ethernet")
            return {"label": "Link", "value": iface, "tone": 1, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "viewers":
            vw = int(snap.get("streamingViewers") or dev.get("streamingViewers") or 0)
            return {"label": "Streams", "value": f"{vw} active", "tone": 2, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "mcp":
            agents = snap.get("liveAgents") or dev.get("liveAgents") or []
            cnt = len(agents) if isinstance(agents, list) else 0
            return {"label": "MCP", "value": f"{cnt} active", "tone": 3 if cnt > 0 else 1, "bars": mcp_bars, "sourceTitle": f"{dev_name} MCP"}
        if field == "agent":
            agents = snap.get("liveAgents") or dev.get("liveAgents") or []
            first = agents[0] if isinstance(agents, list) and agents and isinstance(agents[0], dict) else {}
            actor = str(first.get("agent") or snap.get("lastAgentName") or dev.get("lastAgentName") or "Idle")
            return {"label": "Agent", "value": actor, "tone": 1 if actor == "Idle" else 3, "bars": mcp_bars, "sourceTitle": f"{dev_name} MCP"}
        if field == "op":
            agents = snap.get("liveAgents") or dev.get("liveAgents") or []
            first = agents[0] if isinstance(agents, list) and agents and isinstance(agents[0], dict) else {}
            audit_ok = bool(snap.get("auditChainIntact") or dev.get("auditChainIntact"))
            act = str(first.get("action") or ("Audit verified" if audit_ok else "Read-only ready"))
            return {"label": "Last op", "value": act, "tone": 1, "bars": mcp_bars, "sourceTitle": f"{dev_name} MCP"}
        if field == "role":
            role = str(snap.get("tokenRole") or dev.get("tokenRole") or "None")
            return {"label": "Role", "value": role, "tone": 4 if role == "None" else 1, "bars": mcp_bars, "sourceTitle": dev_name}
        if field == "audit":
            intact = snap.get("auditChainIntact") if "auditChainIntact" in snap else dev.get("auditChainIntact")
            avail = bool(snap.get("auditCardAvailable") or dev.get("auditCardAvailable"))
            val = "Verified" if intact is True else ("Unverified" if avail else "No SD")
            return {"label": "Audit SD", "value": val, "tone": 1 if intact is True else 2, "bars": mcp_bars, "sourceTitle": dev_name}
        if field == "uptime":
            up = snap.get("uptimeSeconds") if snap.get("uptimeSeconds") is not None else dev.get("uptimeSeconds")
            return {"label": "Uptime", "value": self._format_compact_uptime(up), "tone": 1, "bars": rtt_bars, "sourceTitle": dev_name}
        if field == "fw":
            return {"label": "Firmware", "value": str(snap.get("firmware") or dev.get("firmware") or "--"), "tone": 2, "bars": [], "sourceTitle": dev_name}
        return None

    def _evaluate_widget_recipe(self, recipe: dict, dev: dict, snap: dict, mode: str, face_id: str) -> dict:
        primary = (
            self._resolve_live_data_point(str(recipe.get("primaryPoint") or ""), dev, snap)
            or self._resolve_live_data_point("kvm:res", dev, snap)
            or {"label": "Video", "value": "--", "tone": 2, "bars": [], "sourceTitle": str(dev.get("name") or "Mini")}
        )
        raw_title = str(recipe.get("title") or "").strip()[:24]
        title = raw_title or str(primary["sourceTitle"])[:24]
        try:
            rtone = int(recipe.get("tone") or 0)
        except Exception:
            rtone = 0
        tone = rtone if 1 <= rtone <= 5 else int(primary["tone"])
        spark = str(recipe.get("sparkSource") or "auto")
        if spark == "none":
            bars: list[int] = []
        elif spark in ("auto", ""):
            bars = list(primary["bars"])
        elif spark.startswith("dh:"):
            face = spark[3:]
            bars = list((self.desk_hub_cards.get(face) or {}).get("bars") or primary["bars"])
        elif spark == "kvm:rtt":
            bars = list(snap.get("rttHistory") or dev.get("rttHistory") or [])
        elif spark == "kvm:net":
            bars = list(snap.get("netHistory") or dev.get("netHistory") or [])
        elif spark == "kvm:mcp":
            bars = list(snap.get("mcpHistory") or dev.get("mcpHistory") or [])
        else:
            bars = list(primary["bars"])

        rows: list[list[str]] = []
        for binding in (recipe.get("rows") or [])[:3]:
            if not isinstance(binding, dict):
                continue
            resolved = self._resolve_live_data_point(str(binding.get("point") or ""), dev, snap)
            if not resolved:
                continue
            lbl = str(binding.get("label") or "").strip()[:12] or str(resolved["label"])[:12]
            rows.append([lbl, str(resolved["value"])[:16]])

        return {
            "title": title,
            "tag": "LIVE",
            "value": str(primary["value"])[:18],
            "tone": tone,
            "bars": bars[-16:],
            "rows": rows,
            "ttlSec": 120,
            "ageSec": 0,
            "mode": mode,
            "faceId": face_id,
        }

    @staticmethod
    def _synthesize_ondevice_card(
        dev: dict,
        snap: dict,
        face_id: str,
        title_override: str | None = None,
        tone_override: int | None = None,
    ) -> dict:
        title_ov = (title_override or "").strip()[:24]
        if face_id == "health":
            up = LiveFleetHub._format_compact_uptime(snap.get("uptimeSeconds") if snap.get("uptimeSeconds") is not None else dev.get("uptimeSeconds"))
            tx_bps = int(snap.get("netTxBps") if snap.get("netTxBps") is not None else (dev.get("netTxBps") or 0))
            rx_bps = int(snap.get("netRxBps") if snap.get("netRxBps") is not None else (dev.get("netRxBps") or 0))
            net_str = _format_rate_bps(tx_bps + rx_bps)
            if snap.get("wifiConnected") or dev.get("wifiConnected"):
                ssid = str(snap.get("wifiSSID") or dev.get("wifiSSID") or "Wi-Fi")
                rssi = snap.get("wifiRSSI") if snap.get("wifiRSSI") is not None else dev.get("wifiRSSI")
                link_lbl, link_val = "Wi-Fi", f"{ssid} {rssi}dB" if rssi is not None else ssid
            else:
                link_lbl, link_val = "Link", str(snap.get("networkInterface") or dev.get("networkInterface") or "Ethernet")
            intact = snap.get("auditChainIntact") if "auditChainIntact" in snap else dev.get("auditChainIntact")
            avail = bool(snap.get("auditCardAvailable") or dev.get("auditCardAvailable"))
            audit_val = "Verified" if intact is True else ("Unverified" if avail else "No SD")
            tone = tone_override if (tone_override and 1 <= tone_override <= 5) else 1
            net_bars = list(snap.get("netHistory") or dev.get("netHistory") or [])
            return {
                "title": title_ov or f"{dev.get('name', 'Mini')} Health"[:24],
                "tag": "LIVE",
                "value": up[:18],
                "tone": tone,
                "bars": net_bars[-16:],
                "rows": [["Traffic", net_str[:16]], [link_lbl, link_val[:16]], ["Audit SD", audit_val[:16]]],
                "ttlSec": 120,
                "ageSec": 0,
                "mode": "ondevice",
                "faceId": "health",
            }
        if face_id == "mcp":
            agents = snap.get("liveAgents") or dev.get("liveAgents") or []
            count = len(agents) if isinstance(agents, list) else 0
            first_actor = agents[0] if isinstance(agents, list) and agents and isinstance(agents[0], dict) else {}
            actor = str(first_actor.get("agent") or snap.get("lastAgentName") or dev.get("lastAgentName") or "Idle")[:16]
            action = str(first_actor.get("action") or ("Audit verified" if snap.get("auditChainIntact") else "Read-only ready"))[:16]
            role = str(snap.get("tokenRole") or dev.get("tokenRole") or "Control")[:16]
            default_tone = 3 if count > 0 else 1
            tone = tone_override if (tone_override and 1 <= tone_override <= 5) else default_tone
            mcp_bars = list(snap.get("mcpHistory") or dev.get("mcpHistory") or [])
            return {
                "title": title_ov or f"{dev.get('name', 'Mini')} MCP"[:24],
                "tag": "LIVE",
                "value": "0 active" if count == 0 else f"{count} active",
                "tone": tone,
                "bars": mcp_bars[-16:],
                "rows": [["Agent", actor], ["Last op", action], ["Role", role]],
                "ttlSec": 120,
                "ageSec": 0,
                "mode": "ondevice",
                "faceId": "mcp",
            }
        res = str(snap.get("resolutionLabel") or dev.get("resolutionLabel") or "No HDMI")[:18]
        usb_raw = str(snap.get("usbState") or dev.get("usbState") or "Unknown")
        usb = "HID ready" if usb_raw.lower() == "configured" else usb_raw[:16]
        rtt = int(snap.get("latencyMs") or snap.get("latency") or dev.get("latency") or 0)
        rtt_str = f"{rtt} ms" if rtt > 0 else "Direct"
        path_str = f"Relay {dev['relayCode']}" if dev.get("relay") and dev.get("relayCode") else "Direct UDP"
        link_ok = res not in ("No HDMI", "—", "")
        default_tone = 2 if link_ok else 4
        tone = tone_override if (tone_override and 1 <= tone_override <= 5) else default_tone
        rtt_bars = list(snap.get("rttHistory") or dev.get("rttHistory") or [])
        return {
            "title": title_ov or str(dev.get("name") or "JetKVM Mini")[:24],
            "tag": "LIVE",
            "value": res,
            "tone": tone,
            "bars": rtt_bars[-16:],
            "rows": [["USB HID", usb], ["Tailscale", rtt_str[:16]], ["Path", path_str[:16]]],
            "ttlSec": 120,
            "ageSec": 0,
            "mode": "ondevice",
            "faceId": "link",
        }

    def _refresh_desk_hub(self) -> None:
        candidates = self._candidate_desk_hub_urls()
        if not candidates:
            return
        for base in candidates:
            try:
                req = urllib.request.Request(f"{base}/api/telemetry", method="GET")
                with urllib.request.urlopen(req, timeout=1.8) as resp:
                    if resp.status != 200:
                        continue
                    root = json.loads(resp.read().decode("utf-8", errors="replace"))
                if not isinstance(root, dict):
                    continue
                cards_raw = root.get("cards") if isinstance(root.get("cards"), dict) else {}
                live_faces_raw = root.get("live_faces") if isinstance(root.get("live_faces"), dict) else {}
                parsed_cards: dict[str, dict] = {}
                for fid, cdict in cards_raw.items():
                    norm = self._normalize_card_model(cdict, mode="deskhub", face_id=str(fid))
                    if norm:
                        lf = live_faces_raw.get(str(fid))
                        if isinstance(lf, dict):
                            fields = lf.get("fields")
                            if isinstance(fields, list):
                                ext_rows = [
                                    [str(p[0]), str(p[1])]
                                    for p in fields[:6]
                                    if isinstance(p, (list, tuple)) and len(p) >= 2
                                ]
                                if ext_rows:
                                    norm["allRows"] = ext_rows
                            raw_tag = str(lf.get("tag") or "").strip()
                            if raw_tag and raw_tag.upper() not in ("LIVE", "SIM"):
                                norm["statusTag"] = raw_tag
                        parsed_cards[str(fid)] = norm
                parsed_targets: dict[str, dict] = {}
                parsed_labels: dict[str, str] = {}
                for mt in root.get("mini_targets") or []:
                    if isinstance(mt, dict) and mt.get("name") and mt.get("url"):
                        murl = str(mt["url"]).lower().rstrip("/")
                        mname = str(mt["name"])
                        parsed_labels[murl] = mname
                        if murl.startswith("http://"):
                            parsed_labels[murl[7:]] = mname
                auto_push = root.get("auto_push") if isinstance(root.get("auto_push"), dict) else {}
                for lbl, entry in auto_push.items():
                    if not isinstance(entry, dict):
                        continue
                    turl_raw = str(entry.get("url") or "").lower().rstrip("/")
                    if turl_raw:
                        parsed_labels[turl_raw] = str(lbl)
                        if turl_raw.startswith("http://"):
                            parsed_labels[turl_raw[7:]] = str(lbl)
                    pinned = str(entry.get("pinned") or "auto")
                    if pinned == "paused":
                        continue
                    face = str(entry.get("face") or pinned)
                    cdict = entry.get("card")
                    norm = self._normalize_card_model(cdict, mode="deskhub", face_id="auto" if pinned == "auto" else face)
                    if not norm:
                        continue
                    clean_lbl = str(lbl).lower().replace(" ", "").replace("-", "")
                    parsed_targets[clean_lbl] = norm
                    if turl_raw:
                        parsed_targets[turl_raw] = norm
                        if turl_raw.startswith("http://"):
                            parsed_targets[turl_raw[7:]] = norm
                with self._lock:
                    self.active_desk_hub_url = base
                    self.desk_hub_cards = parsed_cards
                    self.desk_hub_active_by_target = parsed_targets
                    self.desk_hub_label_by_url = parsed_labels
                    self.desk_hub_connected = bool(parsed_cards)
                return
            except Exception:
                continue
        with self._lock:
            self.desk_hub_connected = False

    def _notify_desk_hub_pin(
        self,
        dev: dict,
        mode: str,
        face_id: str,
        title_override: str = "",
        tone_override: int = 0,
    ) -> None:
        candidates = self._candidate_desk_hub_urls()
        if not candidates:
            return
        ip = str(dev.get("ip") or "").strip()
        target_url = f"http://{ip}" if ip else str(dev.get("baseURL") or "")
        with self._lock:
            matched_name = (
                self.desk_hub_label_by_url.get(target_url.lower().rstrip("/"))
                or self.desk_hub_label_by_url.get(ip.lower())
                or str(dev.get("name") or "")
            )
        if mode == "macface":
            clean_face = face_id or "pulse"
            pin_face = clean_face if clean_face.startswith("mac_") else f"mac_{clean_face}"
        elif mode == "unraidface":
            clean_face = face_id or "unraid_array_bay"
            pin_face = clean_face if clean_face.startswith("unraid_") else f"unraid_{clean_face}"
        elif mode == "bambuface":
            clean_face = face_id or "bambu_build_plate"
            pin_face = clean_face if clean_face.startswith("bambu_") else f"bambu_{clean_face}"
        elif mode == "deskhub":
            pin_face = face_id or "auto"
        else:
            pin_face = "paused"
        body = json.dumps(
            {
                "target_url": target_url,
                "target_name": matched_name,
                "face_id": pin_face,
                "title": title_override,
                "tone": tone_override,
            }
        ).encode("utf-8")
        for base in candidates:
            try:
                req = urllib.request.Request(
                    f"{base}/api/pin-mini",
                    data=body,
                    headers={"Content-Type": "application/json"},
                    method="POST",
                )
                with urllib.request.urlopen(req, timeout=2.0) as resp:
                    if 200 <= resp.status <= 299:
                        with self._lock:
                            self.active_desk_hub_url = base
                        self._refresh_desk_hub()
                        return
            except Exception:
                continue

    def refresh_now(
        self,
        only_device_id: str | None = None,
        include_screenshots: bool = True,
        force_metadata: bool = False,
    ) -> None:
        if only_device_id is None and not self._refresh_lock.acquire(blocking=False):
            with self._refresh_lock:
                return
        try:
            if only_device_id is None:
                try:
                    suffix, found = fetch_tailscale_status(self.tailscale_fixture)
                    with self._lock:
                        self.tailnet_suffix = suffix
                        self.discovered = found
                        self.tailscale_error = None
                except Exception as exc:
                    with self._lock:
                        self.tailscale_error = str(exc)
            if only_device_id is None or not self.desk_hub_cards:
                self._refresh_desk_hub()

            with self._lock:
                self._rebuild_projected()
                targets = [
                    d
                    for d in self.devices
                    if (not only_device_id or d["id"] == only_device_id) and d.get("fault") != "Offline"
                ]

            tasks = []
            for dev in targets:
                op_ref = (self.overrides.get(dev["id"]) or {}).get("opTokenRef")
                token = self.vault.active_token(dev["host"], dev["id"], op_ref)
                if not token:
                    continue
                sess = self._session_for(dev["host"], dev["baseURL"])
                tasks.append((dev["id"], sess, token))

            if tasks:
                def _poll_with_heal(dev_id: str, sess: JetKVMDeviceSession, token: str, prev_healed: str | None) -> dict:
                    snap = sess.poll(token, include_screenshots, force_metadata)
                    stale = str(snap.get("osServicesCaptureDisplay") or "")
                    avail = snap.get("osServicesAvailableDisplays") or []
                    if (
                        snap.get("fault") == "No HDMI"
                        and snap.get("osServicesConnected")
                        and snap.get("tokenRole") == "Admin"
                        and snap.get("osServicesVideoEnabledSetting")
                        and stale
                        and avail
                        and stale not in avail
                        and prev_healed != stale
                    ):
                        heal = sess.set_os_services_video("", True, token)
                        if heal.get("ok"):
                            time.sleep(1.4)
                            snap = sess.poll(token, include_screenshots, True)
                            if snap.get("fault") == "No HDMI" and (snap.get("osServicesAvailableDisplays") or []):
                                fb = sess.set_os_services_video(str(snap["osServicesAvailableDisplays"][0]), True, token)
                                if fb.get("ok"):
                                    time.sleep(1.4)
                                    snap = sess.poll(token, include_screenshots, True)
                    return snap

                with ThreadPoolExecutor(max_workers=min(8, len(tasks))) as pool:
                    futures = [
                        (
                            dev_id,
                            pool.submit(_poll_with_heal, dev_id, sess, token, self._auto_healed_stale_displays.get(dev_id)),
                        )
                        for dev_id, sess, token in tasks
                    ]
                    for dev_id, fut in futures:
                        try:
                            snap = fut.result(timeout=24)
                        except Exception:
                            continue
                        with self._lock:
                            stale_after = str(snap.get("osServicesCaptureDisplay") or "")
                            avail_after = snap.get("osServicesAvailableDisplays") or []
                            if snap.get("videoReady") or snap.get("osServicesVideoActive") or not stale_after:
                                self._auto_healed_stale_displays.pop(dev_id, None)
                            elif stale_after and stale_after not in avail_after:
                                self._auto_healed_stale_displays[dev_id] = stale_after
                            prev = self.poll_snapshots.get(dev_id)
                            if snap.get("screenshotDataURL") is None and prev:
                                snap["screenshotDataURL"] = prev.get("screenshotDataURL")
                                snap["screenshotCapturedAt"] = prev.get("screenshotCapturedAt")
                            rtt_val = int(snap.get("latencyMs") or snap.get("latency") or 0)
                            if rtt_val > 0:
                                rhist = list(self.rtt_history_by_device.get(dev_id) or [])
                                rhist.append(max(12, min(100, 100 - min(85, rtt_val))))
                                self.rtt_history_by_device[dev_id] = rhist[-16:]
                            agents_list = snap.get("liveAgents") or []
                            mhist = list(self.mcp_history_by_device.get(dev_id) or [])
                            mhist.append(min(100, max(12, (len(agents_list) if isinstance(agents_list, list) else 0) * 32 + 12)))
                            self.mcp_history_by_device[dev_id] = mhist[-16:]
                            total_bps = max(0, int(snap.get("netTxBps") or 0) + int(snap.get("netRxBps") or 0))
                            nhist = list(self.net_history_by_device.get(dev_id) or [])
                            nhist.append(_throughput_bar_height(total_bps))
                            self.net_history_by_device[dev_id] = nhist[-16:]
                            snap["rttHistory"] = list(self.rtt_history_by_device.get(dev_id) or [])
                            snap["mcpHistory"] = list(self.mcp_history_by_device.get(dev_id) or [])
                            snap["netHistory"] = list(self.net_history_by_device.get(dev_id) or [])
                            self.poll_snapshots[dev_id] = snap

            ondevice_pushes: list[tuple[str, JetKVMDeviceSession, dict, str, bool]] = []
            now_mono = time.monotonic()
            with self._lock:
                for dev in self.devices:
                    did = dev["id"]
                    snap = dict(self.poll_snapshots.get(did) or {})
                    snap["rttHistory"] = list(self.rtt_history_by_device.get(did) or snap.get("rttHistory") or [])
                    snap["mcpHistory"] = list(self.mcp_history_by_device.get(did) or snap.get("mcpHistory") or [])
                    snap["netHistory"] = list(self.net_history_by_device.get(did) or snap.get("netHistory") or [])
                    ov = self.overrides.get(did) or {}
                    wmode = ov.get("widgetMode")
                    wface = str(ov.get("widgetFaceId") or "auto")
                    recipe = ov.get("widgetRecipe") if isinstance(ov.get("widgetRecipe"), dict) else None
                    custom = ov.get("customWidget") if isinstance(ov.get("customWidget"), dict) else None
                    needs_activate = did in self._pending_display_activation
                    last_interact = self._last_interactive_action_at.get(did)
                    last_push = self._last_bg_widget_push_at.get(did)
                    kvm_actively_busy = (
                        bool(snap.get("liveAgents"))
                        or bool(snap.get("webUIControlActive"))
                        or int(snap.get("heldKeyCount") or 0) > 0
                        or (last_interact is not None and (now_mono - last_interact) < 8.0)
                    )
                    kvm_busy_snap = kvm_actively_busy or (
                        int(snap.get("streamingViewers") or 0) > 0
                        and last_push is not None
                        and (now_mono - last_push) < 10.0
                    )
                    can_push = (not kvm_actively_busy) if needs_activate else (not kvm_busy_snap)
                    device_ingested_card = dict(snap["deskCard"]) if isinstance(snap.get("deskCard"), dict) else None
                    candidate_card: dict | None = None
                    queued_this_tick = False
                    if wmode in ("composite", "ondevice") and recipe:
                        fresh = self._evaluate_widget_recipe(recipe, dev, snap, str(wmode), wface)
                        candidate_card = fresh
                        if not needs_activate:
                            snap["deskCard"] = fresh
                        self.poll_snapshots[did] = snap
                        if dev.get("fault") != "Offline" and can_push:
                            tok = self._token_for_device(dev)
                            if tok:
                                ondevice_pushes.append((did, self._session_for(dev["host"], dev["baseURL"]), fresh, tok, needs_activate))
                                queued_this_tick = True
                    elif wmode == "custom" and custom:
                        candidate_card = custom
                        if not needs_activate:
                            snap["deskCard"] = custom
                        self.poll_snapshots[did] = snap
                    elif wmode == "ondevice":
                        fresh = self._synthesize_ondevice_card(
                            dev,
                            snap,
                            wface,
                            title_override=custom.get("title") if custom else None,
                            tone_override=int(custom["tone"]) if (custom and custom.get("tone")) else None,
                        )
                        candidate_card = fresh
                        if not needs_activate:
                            snap["deskCard"] = fresh
                        self.poll_snapshots[did] = snap
                        if dev.get("fault") != "Offline" and can_push:
                            tok = self._token_for_device(dev)
                            if tok:
                                ondevice_pushes.append((did, self._session_for(dev["host"], dev["baseURL"]), fresh, tok, needs_activate))
                                queued_this_tick = True
                    elif wmode == "macface":
                        layout_id = wface if wface in ("pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic") else "pulse"
                        active_auto = self._active_desk_hub_card(dev)
                        if not needs_activate and active_auto and active_auto.get("layout") in ("pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic") and active_auto["layout"] != layout_id:
                            layout_id = str(active_auto["layout"])
                            ov_mut = dict(self.overrides.get(did) or {})
                            ov_mut["widgetFaceId"] = layout_id
                            self.overrides[did] = ov_mut
                        base_card = dict(self.desk_hub_cards.get(f"mac_{layout_id}") or self.desk_hub_cards.get("mac_pulse") or device_ingested_card or custom or {})
                        if base_card:
                            base_card["layout"] = layout_id
                            base_card["mode"] = "macface"
                            base_card["faceId"] = layout_id
                            base_card["ttlSec"] = self._resolve_native_face_ttl(base_card, 45)
                            candidate_card = base_card
                            if not needs_activate:
                                snap["deskCard"] = base_card
                        self.poll_snapshots[did] = snap
                    elif wmode in ("unraidface", "bambuface"):
                        valid_set = (
                            ("unraid_array_bay", "unraid_container_wall", "unraid_airwaves", "unraid_load_rings", "unraid_topology", "unraid_strip_chart")
                            if wmode == "unraidface"
                            else ("bambu_build_plate", "bambu_time_dial", "bambu_thermals", "bambu_spool_rack", "bambu_layer_stack", "bambu_job_ticket")
                        )
                        layout_id = wface if wface in valid_set else valid_set[0]
                        active_auto = self._active_desk_hub_card(dev)
                        if not needs_activate and active_auto and active_auto.get("layout") in valid_set and active_auto["layout"] != layout_id:
                            layout_id = str(active_auto["layout"])
                            ov_mut = dict(self.overrides.get(did) or {})
                            ov_mut["widgetFaceId"] = layout_id
                            self.overrides[did] = ov_mut
                        base_card = dict(self.desk_hub_cards.get(layout_id) or self.desk_hub_cards.get(valid_set[0]) or device_ingested_card or custom or {})
                        if base_card:
                            base_card["layout"] = layout_id
                            base_card["mode"] = wmode
                            base_card["faceId"] = layout_id
                            base_card["ttlSec"] = self._resolve_native_face_ttl(base_card, 900 if wmode == "unraidface" else 45)
                            candidate_card = base_card
                            if not needs_activate:
                                snap["deskCard"] = base_card
                        self.poll_snapshots[did] = snap
                    elif wmode == "deskhub":
                        base_card = (
                            self._active_desk_hub_card(dev)
                            if wface == "auto"
                            else (dict(self.desk_hub_cards[wface]) if wface in self.desk_hub_cards else self._active_desk_hub_card(dev))
                        )
                        if not base_card and device_ingested_card:
                            base_card = dict(device_ingested_card)
                        if not base_card and custom:
                            base_card = dict(custom)
                        if base_card:
                            if custom and custom.get("title"):
                                base_card["title"] = str(custom["title"])[:24]
                            if custom and custom.get("tone"):
                                base_card["tone"] = max(1, min(5, int(custom["tone"])))
                            base_card["mode"] = "deskhub"
                            base_card["faceId"] = wface
                            candidate_card = base_card
                            if not needs_activate:
                                snap["deskCard"] = base_card
                        self.poll_snapshots[did] = snap
                    else:
                        auto_card = self._active_desk_hub_card(dev) or device_ingested_card
                        if auto_card:
                            candidate_card = auto_card
                            if not needs_activate:
                                snap["deskCard"] = auto_card
                        self.poll_snapshots[did] = snap
                    if needs_activate and not queued_this_tick and dev.get("fault") != "Offline" and not kvm_actively_busy:
                        card_act = candidate_card or custom
                        tok = self._token_for_device(dev)
                        if isinstance(card_act, dict) and tok:
                            ondevice_pushes.append((did, self._session_for(dev["host"], dev["baseURL"]), card_act, tok, True))
                self._rebuild_projected()
            activated_any = False
            for did_push, sess_push, card_push, tok_push, act_push in ondevice_pushes:
                try:
                    res_push = sess_push.push_display_card(card_push, activate=act_push, token=tok_push)
                    if res_push.get("ok") and not res_push.get("deferred"):
                        with self._lock:
                            self._last_bg_widget_push_at[did_push] = time.monotonic()
                            if act_push and did_push in self._pending_display_activation:
                                self._pending_display_activation.discard(did_push)
                                snap_done = dict(self.poll_snapshots.get(did_push) or {})
                                snap_done["deskCard"] = card_push
                                self.poll_snapshots[did_push] = snap_done
                                activated_any = True
                except Exception:
                    pass
            if activated_any:
                with self._lock:
                    self._rebuild_projected()
            self._broadcast("fleet", self.envelope())
        finally:
            if only_device_id is None and self._refresh_lock.locked():
                try:
                    self._refresh_lock.release()
                except RuntimeError:
                    pass

    def _rebuild_projected(self) -> None:
        now = time.time()
        built = []
        seen_hosts = set()
        for item in self.discovered:
            seen_hosts.add(item["host"].lower())
            built.append(
                self._project_device(
                    dev_id=item["id"],
                    default_name=item["defaultName"],
                    host=item["host"],
                    ip=item["ip"],
                    default_mac=item.get("macAddress"),
                    default_model=item["model"],
                    online=bool(item["online"]),
                    direct_addr=item.get("directAddr"),
                    relay_code=item.get("relayCode"),
                    default_ssh=item["pairedSSHHost"],
                    default_screen=item["defaultScreen"],
                    now=now,
                )
            )
        for manual in self.manual_entries:
            h_low = str(manual.get("host", "")).lower()
            if not h_low or h_low in seen_hosts:
                continue
            seen_hosts.add(h_low)
            built.append(
                self._project_device(
                    dev_id=str(manual["id"]),
                    default_name=str(manual["name"]),
                    host=str(manual["host"]),
                    ip=str(manual.get("ip") or manual["host"]),
                    default_mac=None,
                    default_model=str(manual.get("model") or "JetKVM Mini"),
                    online=True,
                    direct_addr=None,
                    relay_code=None,
                    default_ssh=str(manual.get("ssh") or ""),
                    default_screen=str(manual.get("screen") or "mac"),
                    now=now,
                )
            )
        self.devices = built

    def _project_device(
        self,
        dev_id: str,
        default_name: str,
        host: str,
        ip: str,
        default_mac: str | None,
        default_model: str,
        online: bool,
        direct_addr: str | None,
        relay_code: str | None,
        default_ssh: str,
        default_screen: str,
        now: float,
    ) -> dict:
        ov = self.overrides.get(dev_id) or {}
        op_ref = ov.get("opTokenRef")
        has_token, token_source = self.vault.token_meta(host, dev_id, op_ref)
        snap = self.poll_snapshots.get(dev_id) or {}
        model = ov.get("model") or default_model
        explicit_scheme = ov.get("scheme")
        if explicit_scheme in ("http", "https"):
            base_scheme = explicit_scheme
        else:
            base_scheme = (
                "http"
                if (
                    model == "JetKVM Mini"
                    or host.endswith(".ts.net")
                    or host.startswith("100.")
                    or host.startswith("127.")
                    or host.startswith("localhost")
                )
                else "https"
            )
        base_url = f"{base_scheme}://{host}"

        screen = ov.get("screen") or default_screen
        if not ov.get("screen") and snap.get("guestOS"):
            if snap["guestOS"] == "macos":
                screen = "mac"
            elif snap["guestOS"] == "windows":
                screen = "windows"

        is_relay = bool(online and not direct_addr and relay_code)
        if not online:
            fault = "Offline"
        elif not has_token:
            fault = "Needs token"
        else:
            fault = snap.get("fault")

        cap_ts = snap.get("screenshotCapturedAt")
        if isinstance(cap_ts, (int, float)):
            age_seconds = max(0, int(round(now - cap_ts)))
            captured_ms = cap_ts * 1000.0
        else:
            age_seconds = None
            captured_ms = None

        latency = snap.get("latencyMs")
        ladder = []
        if not online:
            ladder.append(
                {
                    "id": "ts-down",
                    "tier": "Tailscale WireGuard",
                    "endpoint": ip,
                    "state": "Failed",
                    "detail": "Peer offline in tailnet",
                }
            )
        elif direct_addr:
            rtt_text = f"{latency} ms HTTP RTT" if latency is not None else "Direct UDP active"
            ladder.append(
                {
                    "id": "ts-direct",
                    "tier": "Tailscale Direct UDP",
                    "endpoint": direct_addr,
                    "state": "Selected",
                    "detail": rtt_text,
                }
            )
            if relay_code:
                ladder.append(
                    {
                        "id": "ts-derp",
                        "tier": f"Tailscale DERP ({relay_code})",
                        "endpoint": f"derp-{relay_code}",
                        "state": "Standby",
                        "detail": "Fallback relay ready",
                    }
                )
        else:
            code = relay_code or "derp"
            ladder.append(
                {
                    "id": "ts-direct",
                    "tier": "Tailscale Direct UDP",
                    "endpoint": ip,
                    "state": "Skipped",
                    "detail": "No direct UDP path",
                }
            )
            ladder.append(
                {
                    "id": "ts-derp",
                    "tier": f"Tailscale DERP ({code})",
                    "endpoint": f"derp-{code}",
                    "state": "Selected",
                    "detail": f"{latency} ms relayed" if latency is not None else "Relayed",
                }
            )

        api_state = (
            "Selected"
            if (has_token and fault not in ("Token invalid", "API off"))
            else ("Failed" if has_token else "Standby")
        )
        api_detail = (
            (f"{snap['tokenRole']} token authenticated" if snap.get("tokenRole") else (snap.get("authError") or "Authenticated"))
            if has_token
            else "Awaiting API token"
        )
        ladder.append(
            {
                "id": "api-http",
                "tier": f"JetKVM API ({base_scheme.upper()})",
                "endpoint": f"{host}/api/rpc",
                "state": api_state,
                "detail": api_detail,
            }
        )
        lan_ip = snap.get("lanIP")
        if isinstance(lan_ip, str) and lan_ip:
            iface = f" ({snap['networkInterface']})" if snap.get("networkInterface") else ""
            ladder.append(
                {
                    "id": "lan-ip",
                    "tier": f"Local LAN{iface}",
                    "endpoint": lan_ip,
                    "state": "Standby",
                    "detail": "Physical Mini display IP",
                }
            )

        return {
            "id": dev_id,
            "name": ov.get("name") or default_name,
            "screen": screen,
            "age": age_seconds,
            "capturedAtMs": captured_ms,
            "liveImage": snap.get("screenshotDataURL"),
            "model": model,
            "ip": ip,
            "lanIP": lan_ip or ip,
            "ipv6Address": snap.get("ipv6Address"),
            "networkInterface": snap.get("networkInterface"),
            "sku": snap.get("sku"),
            "deviceID": snap.get("deviceID"),
            "macAddress": snap.get("macAddress") or default_mac,
            "wifiConnected": bool(snap.get("wifiConnected", False)),
            "wifiSSID": snap.get("wifiSSID"),
            "wifiRSSI": snap.get("wifiRSSI"),
            "wifiHotspotActive": bool(snap.get("wifiHotspotActive", False)),
            "wifiHotspotSSID": snap.get("wifiHotspotSSID"),
            "wifiHotspotStations": int(snap.get("wifiHotspotStations") or 0),
            "cloudConnected": bool(snap.get("cloudConnected", False)),
            "cloudDomain": snap.get("cloudDomain"),
            "displayRotation": str(snap.get("displayRotation") or "270"),
            "backlightBrightness": int(snap.get("backlightBrightness", 35)),
            "backlightDimAfter": int(snap.get("backlightDimAfter", 0)),
            "backlightOffAfter": int(snap.get("backlightOffAfter", 0)),
            "usbDebuggingActive": bool(snap.get("usbDebuggingActive", False)),
            "tailscaleOnlyEnabled": bool(snap.get("tailscaleOnlyEnabled", False)),
            "jigglerEnabled": bool(snap.get("jigglerEnabled", False)),
            "uptimeSeconds": snap.get("uptimeSeconds"),
            "resetReason": snap.get("resetReason"),
            "viewerConnected": bool(snap.get("viewerConnected", False)),
            "viewerSource": snap.get("viewerSource"),
            "viewerPeer": snap.get("viewerPeer"),
            "viewerConnectedMs": snap.get("viewerConnectedMs"),
            "activityFresh": snap.get("activityFresh"),
            "activityConfirmedAtMs": snap.get("activityConfirmedAtMs"),
            "localWebRTCOpen": False,
            "liveAgents": snap.get("liveAgents") or [],
            "lastAgentName": snap.get("lastAgentName"),
            "lastModelName": snap.get("lastModelName"),
            "auditCardAvailable": bool(snap.get("auditCardAvailable", False)),
            "auditChainIntact": snap.get("auditChainIntact"),
            "auditVerifiedLines": snap.get("auditVerifiedLines"),
            "auditFileBytes": snap.get("auditFileBytes"),
            "netTxBps": snap.get("netTxBps"),
            "netRxBps": snap.get("netRxBps"),
            "wolDevices": snap.get("wolDevices") or [],
            "host": host,
            "baseURL": base_url,
            "ssh": ov.get("ssh") if ov.get("ssh") is not None else default_ssh,
            "latency": latency,
            "relay": is_relay,
            "relayCode": relay_code,
            "layout": snap.get("keyboardLayout") or "en-US",
            "quality": "Auto",
            "resolutionLabel": snap.get("resolutionLabel"),
            "fps": snap.get("fps"),
            "streamingViewers": snap.get("streamingViewers"),
            "usbState": snap.get("usbState"),
            "firmware": snap.get("firmware"),
            "osServicesConnected": bool(snap.get("osServicesConnected", False)),
            "osServicesStatusReady": bool(snap.get("osServicesStatusReady", False)),
            "osServicesVersion": snap.get("osServicesVersion"),
            "osServicesVideoActive": bool(snap.get("osServicesVideoActive", False)),
            "osServicesVideoEnabledSetting": bool(snap.get("osServicesVideoEnabledSetting", False)),
            "osServicesCaptureDisplay": snap.get("osServicesCaptureDisplay"),
            "osServicesAvailableDisplays": snap.get("osServicesAvailableDisplays") or [],
            "guestClipboardReady": bool(snap.get("guestClipboardReady", False)),
            "guestTerminalReady": bool(snap.get("guestTerminalReady", False)),
            "hostCpuPct": snap.get("hostCpuPct"),
            "hostMemPct": snap.get("hostMemPct"),
            "hostLoad1m": snap.get("hostLoad1m"),
            "hostThermalState": snap.get("hostThermalState"),
            "hostOnAc": snap.get("hostOnAc"),
            "hostBatteryPct": snap.get("hostBatteryPct"),
            "hostSessionLocked": snap.get("hostSessionLocked"),
            "hostSensitiveContext": snap.get("hostSensitiveContext"),
            "tokenConfigured": has_token,
            "tokenSource": token_source,
            "tokenRole": snap.get("tokenRole"),
            "authError": snap.get("authError"),
            "fault": fault,
            "lcdPage": int(self.lcd_pages.get(dev_id, 0)),
            "widgetMode": ov.get("widgetMode"),
            "widgetFaceId": ov.get("widgetFaceId"),
            "widgetRecipe": ov.get("widgetRecipe"),
            "deskCard": snap.get("deskCard") or (
                ov.get("customWidget")
                if (ov.get("widgetMode") == "custom" and dev_id not in self._pending_display_activation)
                else None
            ),
            "rttHistory": list(snap.get("rttHistory") or self.rtt_history_by_device.get(dev_id) or []),
            "mcpHistory": list(snap.get("mcpHistory") or self.mcp_history_by_device.get(dev_id) or []),
            "netHistory": list(snap.get("netHistory") or self.net_history_by_device.get(dev_id) or []),
            "media": snap.get("media") or [],
            "ladder": ladder,
            "isLive": True,
        }

    def _find_device(self, dev_id: str) -> dict | None:
        with self._lock:
            return next((d for d in self.devices if d["id"] == dev_id), None)

    def _token_for_device(self, dev: dict) -> str | None:
        op_ref = (self.overrides.get(dev["id"]) or {}).get("opTokenRef")
        return self.vault.active_token(dev["host"], dev["id"], op_ref)

    def _apply_shot_outcome(self, dev_id: str, shot: str | None) -> None:
        if not shot:
            return
        with self._lock:
            snap = dict(self.poll_snapshots.get(dev_id) or {})
            snap["screenshotDataURL"] = shot
            snap["screenshotCapturedAt"] = time.time()
            snap["fault"] = None
            self.poll_snapshots[dev_id] = snap
            self._rebuild_projected()
        self._broadcast("fleet", self.envelope())

    def handle_action(self, body: dict, idem_key: str | None = None) -> dict:
        fp = ""
        ev: threading.Event | None = None
        if idem_key:
            fp = json.dumps(body, sort_keys=True, separators=(",", ":"))
            while True:
                wait_ev: threading.Event | None = None
                with self._lock:
                    cached = self._idempotency.get(idem_key)
                    if cached is not None:
                        cached_fp, cached_res = cached
                        if cached_fp != fp:
                            return {"ok": False, "notice": "Idempotency key reused with different request body"}
                        return cached_res
                    inflight = self._idempotency_inflight.get(idem_key)
                    if inflight is not None:
                        wait_ev, inflight_fp = inflight
                        if inflight_fp != fp:
                            return {"ok": False, "notice": "Idempotency key reused with different request body"}
                    else:
                        ev = threading.Event()
                        self._idempotency_inflight[idem_key] = (ev, fp)
                        break
                if wait_ev is not None:
                    wait_ev.wait(timeout=30.0)

        result: dict | None = None
        try:
            result = self._execute_action(body)
            return result
        finally:
            if idem_key and ev is not None:
                with self._lock:
                    if result is not None:
                        self._idempotency[idem_key] = (fp, result)
                        while len(self._idempotency) > 128:
                            self._idempotency.popitem(last=False)
                    self._idempotency_inflight.pop(idem_key, None)
                    ev.set()

    def _execute_action(self, body: dict) -> dict:
        action_type = str(body.get("type") or "")
        dev_id = str(body.get("id") or "")
        self.touch_viewer()

        if action_type == "liveRefresh":
            only = dev_id if dev_id else None
            self.refresh_now(only_device_id=only, include_screenshots=True, force_metadata=True)
            with self._lock:
                has_shots = any(d.get("liveImage") for d in self.devices)
            note = (
                "Refreshed live Tailscale snapshots"
                if has_shots
                else "Tailscale refreshed · add API token to capture screenshots"
            )
            return {"ok": True, "notice": note, "fleet": self.envelope()}

        if action_type == "liveSetPollPaused":
            paused = bool(body.get("paused", False))
            with self._lock:
                self.polling_paused = paused
            if not paused:
                self.refresh_now(include_screenshots=True, force_metadata=False)
            return {"ok": True, "fleet": self.envelope()}

        if action_type == "liveCycleLcd":
            with self._lock:
                self.lcd_pages[dev_id] = (self.lcd_pages.get(dev_id, 0) + 1) % 4
                self._rebuild_projected()
            self._broadcast("fleet", self.envelope())
            return {"ok": True, "fleet": self.envelope()}

        if action_type == "liveSaveSettings":
            dev = self._find_device(dev_id)
            if not dev:
                return {"ok": False, "notice": "Device not found"}
            op_failed_msg = None
            with self._lock:
                ov = dict(self.overrides.get(dev_id) or {})
                name = str(body.get("name") or "").strip()
                if name:
                    ov["name"] = name
                if "ssh" in body and body.get("ssh") is not None:
                    ov["ssh"] = str(body.get("ssh")).strip()
                if body.get("screen"):
                    ov["screen"] = str(body["screen"])
                if body.get("model"):
                    ov["model"] = str(body["model"])
                note = f"Saved settings for {ov.get('name') or dev['name']}"
                token_in = _extract_token_or_op_ref(str(body.get("token") or ""))
                if token_in:
                    if token_in.startswith("op://"):
                        return {
                            "ok": False,
                            "notice": "1Password op:// references are supported in the native macOS app only. Paste a jk_… token in WebUI.",
                            "fleet": self.envelope(),
                        }
                    else:
                        ov.pop("opTokenRef", None)
                        _, store_name = self.vault.save_secret(dev["host"], token_in)
                        note = f"API token saved to {store_name} for {ov.get('name') or dev['name']}"
                    if dev["host"] in self.sessions:
                        self.sessions[dev["host"]].invalidate_static_cache()
                self.overrides[dev_id] = ov
                self._persist_config()
                self._rebuild_projected()
            if op_failed_msg:
                return {"ok": False, "notice": op_failed_msg, "fleet": self.envelope()}
            self.refresh_now(only_device_id=dev_id, include_screenshots=True, force_metadata=True)
            if token_in:
                refreshed = self._find_device(dev_id)
                if refreshed:
                    rfault = refreshed.get("fault")
                    rname = refreshed.get("name") or dev["name"]
                    if rfault == "Token invalid":
                        return {
                            "ok": False,
                            "notice": f"Token rejected (401). Copy the full jk_… key from Settings → Agents and API on {rname}.",
                            "fleet": self.envelope(),
                        }
                    if rfault == "API off":
                        return {
                            "ok": False,
                            "notice": f"Agents and API access is off on {rname} (403). Turn it on in Settings → Agents and API.",
                            "fleet": self.envelope(),
                        }
                    if rfault == "Offline":
                        return {
                            "ok": False,
                            "notice": f"Saved token, but {rname} is unreachable right now.",
                            "fleet": self.envelope(),
                        }
                    if refreshed.get("tokenRole"):
                        note = f"Connected to {rname} · {refreshed['tokenRole']} access verified"
            return {"ok": True, "notice": note, "fleet": self.envelope()}

        if action_type == "liveClearToken":
            dev = self._find_device(dev_id)
            if not dev:
                return {"ok": False, "notice": "Device not found"}
            with self._lock:
                ov = dict(self.overrides.get(dev_id) or {})
                old_op = ov.pop("opTokenRef", None)
                self.overrides[dev_id] = ov
                self.vault.clear_secret(dev["host"], old_op)
                self.poll_snapshots.pop(dev_id, None)
                if dev["host"] in self.sessions:
                    self.sessions[dev["host"]].invalidate_static_cache()
                self._persist_config()
                self._rebuild_projected()
            self._broadcast("fleet", self.envelope())
            store_name = "Keychain" if self.vault.use_macos_keychain else "Local Vault"
            return {"ok": True, "notice": f"Removed API token from {store_name} for {dev['name']}", "fleet": self.envelope()}

        if action_type == "liveAddManual":
            raw_host = str(body.get("host") or "").strip()
            ep = parse_valid_jetkvm_endpoint(raw_host)
            if not ep:
                return {"ok": False, "notice": "Enter a valid Tailscale or LAN hostname or IP"}
            token_in = _extract_token_or_op_ref(str(body.get("token") or ""))
            if token_in.startswith("op://"):
                return {
                    "ok": False,
                    "notice": "1Password op:// references are supported in the native macOS app only. Paste a jk_… token in WebUI.",
                }
            cleaned_host = ep["canonical"]
            scheme_override = ep["scheme"]
            bare_ip = ep["host"].strip("[]")
            with self._lock:
                existing_same_host = next(
                    (m for m in self.manual_entries if str(m.get("host", "")).lower() == cleaned_host.lower()),
                    None,
                )
                if existing_same_host and existing_same_host.get("id"):
                    slug = str(existing_same_host["id"])
                elif ep["is_ip"] or ep["port"] is not None:
                    slug = re.sub(r"[^a-z0-9]+", "-", cleaned_host.lower()).strip("-") or "kvm"
                else:
                    base_slug = bare_ip.split(".")[0].lower() or "kvm"
                    collides = any(
                        m.get("id") == base_slug and str(m.get("host", "")).lower() != cleaned_host.lower()
                        for m in self.manual_entries
                    )
                    slug = (
                        re.sub(r"[^a-z0-9]+", "-", cleaned_host.lower()).strip("-")
                        if collides
                        else base_slug
                    )
                name = str(body.get("name") or "").strip() or slug
                entry = {
                    "id": slug,
                    "name": name,
                    "host": cleaned_host,
                    "ip": bare_ip,
                    "screen": str(body.get("screen") or "mac"),
                    "model": str(body.get("model") or "JetKVM Mini"),
                    "ssh": str(body.get("ssh") or "").strip(),
                }
                self.manual_entries = [
                    m
                    for m in self.manual_entries
                    if str(m.get("host", "")).lower() != cleaned_host.lower()
                ]
                self.manual_entries.append(entry)
                ov = dict(self.overrides.get(slug) or {})
                if scheme_override:
                    ov["scheme"] = scheme_override
                if token_in:
                    ov.pop("opTokenRef", None)
                    self.vault.save_secret(cleaned_host, token_in)
                if ov:
                    self.overrides[slug] = ov
                self._persist_config()
                self._rebuild_projected()
            self.refresh_now(only_device_id=slug, include_screenshots=True, force_metadata=True)
            return {"ok": True, "notice": f"Added {name} ({cleaned_host})", "fleet": self.envelope()}

        dev = self._find_device(dev_id)
        if not dev:
            return {"ok": False, "notice": "Device not found"}
        token = self._token_for_device(dev)
        sess = self._session_for(dev["host"], dev["baseURL"])

        if action_type == "liveLoadCategory":
            category = str(body.get("category") or "general")
            snap_cat = sess.load_settings_category(category, token)
            return {
                "ok": True,
                "deviceSettings": {"id": dev_id, **snap_cat},
            }

        if action_type == "liveLocalAuth":
            op = str(body.get("op") or "status")
            out = sess.manage_local_auth(
                op=op,
                mode=str(body.get("mode") or "password"),
                password=str(body.get("password") or ""),
                old_password=str(body.get("oldPassword") or ""),
                new_password=str(body.get("newPassword") or ""),
            )
            reply: dict[str, object] = {
                "ok": out["ok"],
                "notice": f"{dev['name']}: {out['message']}" if op != "status" or not out["ok"] else "",
            }
            if "localAuth" in out:
                reply["localAuth"] = {"id": dev_id, "state": out["localAuth"]}
            return reply

        if not token:
            return {"ok": False, "notice": "Configure an API token in Settings first"}

        if action_type == "liveCallRpc":
            rpc_method = str(body.get("method") or "")
            raw_params = body.get("params")
            rpc_params = raw_params if isinstance(raw_params, dict) else None
            label = str(body.get("label") or rpc_method)
            refresh_cat = str(body.get("refreshCategory") or "")
            out = sess.invoke_allowed_rpc(rpc_method, rpc_params, token)
            is_write = rpc_method in ALLOWED_RPC_WRITE_METHODS
            if is_write:
                with self._lock:
                    self._last_interactive_action_at[dev_id] = time.monotonic()
            if out["ok"] and is_write and rpc_method not in ("reboot", "factoryReset"):
                self.refresh_now(only_device_id=dev_id, include_screenshots=False, force_metadata=True)
            resp_obj: dict[str, object] = {
                "ok": out["ok"],
                "rpcResult": {
                    "id": dev_id,
                    "method": rpc_method,
                    "ok": out["ok"],
                    "result": out.get("result"),
                    "error": None if out["ok"] else out["message"],
                },
                "fleet": self.envelope(),
            }
            if not out["ok"]:
                resp_obj["notice"] = f"{dev['name']}: {out['message']}"
            elif label and is_write:
                resp_obj["notice"] = f"{dev['name']}: {label}"
            if out["ok"] and refresh_cat in CATEGORY_RPC_READS and rpc_method not in ("reboot", "factoryReset"):
                cat_data = sess.load_settings_category(refresh_cat, token)
                resp_obj["deviceSettings"] = {"id": dev_id, **cat_data}
            return resp_obj

        if action_type in (
            "liveRemoteDrag",
            "liveRemoteScroll",
            "liveShortcut",
            "liveTypeHid",
            "liveWake",
            "liveToggleMedia",
            "liveSendWOL",
            "liveRegionZoom",
            "liveRemoteClick",
            "liveSetOsDisplay",
            "liveGuestTerminal",
            "livePushGuestClipboard",
            "livePullGuestClipboard",
        ):
            with self._lock:
                self._last_interactive_action_at[dev_id] = time.monotonic()

        if action_type == "liveRemoteDrag":
            x1 = int(body.get("from_x", body.get("x1", 0)))
            y1 = int(body.get("from_y", body.get("y1", 0)))
            x2 = int(body.get("to_x", body.get("x2", 0)))
            y2 = int(body.get("to_y", body.get("y2", 0)))
            quiet = bool(body.get("quiet", True))
            out = sess.remote_drag(x1, y1, x2, y2, token)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            note = "" if (out["ok"] and quiet) else (f"Dragged on {dev['name']}" if out["ok"] else f"{dev['name']}: {out['message']}")
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveRemoteScroll":
            x = int(body.get("x", 0))
            y = int(body.get("y", 0))
            dx = int(body.get("dx", 0))
            dy = int(body.get("dy", 0))
            direction = body.get("direction")
            amount = body.get("amount")
            out = sess.remote_scroll(x, y, dx, dy, token, direction=direction, amount=amount)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            note = "" if out["ok"] else f"{dev['name']}: {out['message']}"
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveShortcut":
            label = str(body.get("label") or "Shortcut")
            keys = str(body.get("keys") or "")
            quiet = bool(body.get("quiet", False))
            out = sess.press_shortcut(keys, token)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            elif out["ok"]:
                self.refresh_now(only_device_id=dev_id, include_screenshots=True, force_metadata=False)
            note = "" if (out["ok"] and quiet) else (f"Sent {label} to {dev['name']}" if out["ok"] else f"{dev['name']}: {out['message']}")
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveTypeHid":
            text = str(body.get("text") or "")
            quiet = bool(body.get("quiet", False))
            out = sess.type_text(text, token)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            note = "" if (out["ok"] and quiet) else (f"Typed {len(text)} characters on {dev['name']}" if out["ok"] else f"{dev['name']}: {out['message']}")
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveWake":
            out = sess.wake_host(token)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            else:
                time.sleep(0.5)
                self.refresh_now(only_device_id=dev_id, include_screenshots=True, force_metadata=False)
            note = f"Sent USB wake pulse to {dev['name']}" if out["ok"] else f"{dev['name']}: {out['message']}"
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveToggleMedia":
            filename = str(body.get("filename") or "")
            mount = bool(body.get("mount", True))
            out = sess.toggle_media(filename, mount, token)
            self.refresh_now(only_device_id=dev_id, include_screenshots=False, force_metadata=True)
            return {"ok": out["ok"], "notice": out["message"], "fleet": self.envelope()}

        if action_type == "liveSetDisplayRotation":
            rotation = str(body.get("rotation") or "270")
            out = sess.set_display_rotation(rotation, token)
            self.refresh_now(only_device_id=dev_id, include_screenshots=False, force_metadata=True)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}", "fleet": self.envelope()}

        if action_type == "liveSetBacklight":
            brightness = int(body.get("brightness", 35))
            out = sess.set_backlight(brightness, token)
            self.refresh_now(only_device_id=dev_id, include_screenshots=False, force_metadata=True)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}", "fleet": self.envelope()}

        if action_type == "livePushDisplayCard":
            raw_mode = str(body.get("mode") or "custom")
            norm_mode = raw_mode if raw_mode in ("deskhub", "ondevice", "composite", "macface", "unraidface", "bambuface") else "custom"
            raw_face = str(body.get("faceId") or "")
            norm_face = raw_face or (
                "auto" if norm_mode == "deskhub"
                else ("link" if norm_mode == "ondevice"
                      else ("pulse" if norm_mode == "macface"
                            else ("unraid_array_bay" if norm_mode == "unraidface"
                                  else ("bambu_build_plate" if norm_mode == "bambuface" else norm_mode))))
            )
            in_card = body.get("card") if isinstance(body.get("card"), dict) else {}
            in_recipe = body.get("recipe") if isinstance(body.get("recipe"), dict) else None

            if not self.desk_hub_cards:
                self._refresh_desk_hub()

            with self._lock:
                snap_cur = dict(self.poll_snapshots.get(dev_id) or {})
                if norm_mode == "macface":
                    layout_id = norm_face if norm_face in ("pulse", "twin_dials", "channels", "traffic", "agent_watch", "mosaic") else "pulse"
                    source = self.desk_hub_cards.get(f"mac_{layout_id}") or self.desk_hub_cards.get("mac_pulse")
                    has_in_ttl = isinstance(in_card, dict) and (
                        "ttlSec" in in_card
                        or "ttl_sec" in in_card
                        or (isinstance(in_card.get("telemetry"), dict) and ("ttl_sec" in in_card["telemetry"] or "ttlSec" in in_card["telemetry"]))
                    )
                    base_c = dict(source) if source else (self._normalize_card_model(in_card, "macface", layout_id) or {})
                    base_c.setdefault("title", str(in_card.get("title") or layout_id.replace("_", " ").title())[:24])
                    base_c.setdefault("value", str(in_card.get("value") or "--")[:18])
                    base_c.setdefault("tone", 1)
                    base_c.setdefault("bars", [])
                    base_c.setdefault("rows", [])
                    base_c["tag"] = "LIVE"
                    base_c["ttlSec"] = self._resolve_native_face_ttl(source, 45) if source else (self._resolve_native_face_ttl(in_card, 45) if has_in_ttl else 45)
                    raw_age = (source if source else in_card).get("ageSec", (source if source else in_card).get("age_sec", 0))
                    try:
                        base_c["ageSec"] = max(0, int(raw_age or 0))
                    except (TypeError, ValueError):
                        base_c["ageSec"] = 0
                    base_c["mode"] = "macface"
                    base_c["faceId"] = layout_id
                    base_c["layout"] = layout_id
                    if "telemetry" not in base_c:
                        base_c["telemetry"] = in_card.get("telemetry") or {"missing": True, "cpu": 0, "ram": 0, "down": 0, "up": 0, "net": 0, "agents": 0, "calls": 0}
                    resolved = base_c
                elif norm_mode in ("unraidface", "bambuface"):
                    valid_set = (
                        ("unraid_array_bay", "unraid_container_wall", "unraid_airwaves", "unraid_load_rings", "unraid_topology", "unraid_strip_chart")
                        if norm_mode == "unraidface"
                        else ("bambu_build_plate", "bambu_time_dial", "bambu_thermals", "bambu_spool_rack", "bambu_layer_stack", "bambu_job_ticket")
                    )
                    layout_id = norm_face if norm_face in valid_set else valid_set[0]
                    default_ttl = 900 if norm_mode == "unraidface" else 45
                    source = self.desk_hub_cards.get(layout_id) or self.desk_hub_cards.get(valid_set[0])
                    has_in_ttl = isinstance(in_card, dict) and (
                        "ttlSec" in in_card
                        or "ttl_sec" in in_card
                        or (isinstance(in_card.get("telemetry"), dict) and ("ttl_sec" in in_card["telemetry"] or "ttlSec" in in_card["telemetry"]))
                    )
                    base_c = dict(source) if source else (self._normalize_card_model(in_card, norm_mode, layout_id) or {})
                    base_c.setdefault("title", str(in_card.get("title") or layout_id.replace("_", " ").title())[:24])
                    base_c.setdefault("value", str(in_card.get("value") or "--")[:18])
                    base_c.setdefault("tone", 1)
                    base_c.setdefault("bars", [])
                    base_c.setdefault("rows", [])
                    base_c["tag"] = "LIVE"
                    base_c["ttlSec"] = self._resolve_native_face_ttl(source, default_ttl) if source else (self._resolve_native_face_ttl(in_card, default_ttl) if has_in_ttl else default_ttl)
                    raw_age = (source if source else in_card).get("ageSec", (source if source else in_card).get("age_sec", 0))
                    try:
                        base_c["ageSec"] = max(0, int(raw_age or 0))
                    except (TypeError, ValueError):
                        base_c["ageSec"] = 0
                    base_c["mode"] = norm_mode
                    base_c["faceId"] = layout_id
                    base_c["layout"] = layout_id
                    if "telemetry" not in base_c:
                        base_c["telemetry"] = in_card.get("telemetry") or {"missing": True}
                    resolved = base_c
                elif norm_mode == "deskhub":
                    source = (
                        self._active_desk_hub_card(dev)
                        or self.desk_hub_cards.get("array" if dev.get("screen") == "unraid" else "ram")
                        or self.desk_hub_cards.get("ram")
                        or self.desk_hub_cards.get("array")
                        if norm_face == "auto"
                        else self.desk_hub_cards.get(norm_face)
                    )
                    base_c = dict(source) if source else (self._normalize_card_model(in_card, "deskhub", norm_face) or {})
                    if not base_c:
                        base_c = {
                            "title": str(in_card.get("title") or dev["name"])[:24],
                            "tag": "LIVE",
                            "value": str(in_card.get("value") or "--")[:18],
                            "tone": 2,
                            "bars": [],
                            "rows": [],
                            "ttlSec": 120,
                            "ageSec": 0,
                        }
                    t_in = str((in_recipe or {}).get("title") or in_card.get("title") or "").strip()[:24]
                    if t_in:
                        base_c["title"] = t_in
                    try:
                        tone_in = int((in_recipe or {}).get("tone") if in_recipe and "tone" in in_recipe else (in_card.get("tone") or 0))
                        if 1 <= tone_in <= 5:
                            base_c["tone"] = tone_in
                    except Exception:
                        pass
                    base_c["tag"] = "LIVE"
                    base_c["mode"] = "deskhub"
                    base_c["faceId"] = norm_face
                    resolved = base_c
                elif norm_mode in ("composite", "ondevice") and in_recipe and in_recipe.get("primaryPoint"):
                    resolved = self._evaluate_widget_recipe(in_recipe, dev, snap_cur, norm_mode, norm_face)
                elif norm_mode == "ondevice":
                    try:
                        tone_in = int(in_card.get("tone") or 0)
                    except Exception:
                        tone_in = 0
                    resolved = self._synthesize_ondevice_card(
                        dev,
                        snap_cur,
                        norm_face,
                        title_override=str(in_card.get("title") or ""),
                        tone_override=tone_in if 1 <= tone_in <= 5 else None,
                    )
                else:
                    norm_custom = self._normalize_card_model(
                        {
                            "title": in_card.get("title") or "Custom",
                            "tag": in_card.get("tag") or "CUSTOM",
                            "value": in_card.get("value") or "--",
                            "tone": in_card.get("tone", 2),
                            "bars": in_card.get("bars") or [],
                            "rows": in_card.get("rows") or [],
                            "ttl_sec": max(300, int(in_card.get("ttlSec") or in_card.get("ttl_sec") or 3600)),
                            "age_sec": 0,
                        },
                        mode="custom",
                        face_id="custom",
                    )
                    resolved = norm_custom or {
                        "title": "Custom",
                        "tag": "CUSTOM",
                        "value": "--",
                        "tone": 2,
                        "bars": [],
                        "rows": [],
                        "ttlSec": 3600,
                        "ageSec": 0,
                        "mode": "custom",
                        "faceId": "custom",
                    }

            out = sess.push_display_card(resolved, activate=True, token=token)
            if not out["ok"]:
                return {"ok": False, "notice": f"{dev['name']}: {out['message']}", "fleet": self.envelope()}

            default_hub = self.desk_hub_cards.get(norm_face) if (norm_mode == "deskhub" and norm_face != "auto") else None
            title_ov = resolved["title"] if (default_hub and resolved["title"] != default_hub.get("title")) else ""
            tone_ov = int(resolved["tone"]) if (default_hub and resolved["tone"] != default_hub.get("tone")) else 0
            self._notify_desk_hub_pin(dev, norm_mode, norm_face, title_ov, tone_ov)

            is_deferred = bool(out.get("deferred"))
            with self._lock:
                prev_card = (self.poll_snapshots.get(dev_id) or {}).get("deskCard")
                ov = dict(self.overrides.get(dev_id) or {})
                ov["widgetMode"] = norm_mode
                ov["widgetFaceId"] = norm_face
                if in_recipe:
                    ov["widgetRecipe"] = in_recipe
                else:
                    ov.pop("widgetRecipe", None)
                ov["customWidget"] = resolved
                self.overrides[dev_id] = ov
                self._persist_config()
                self.lcd_pages[dev_id] = 0
                snap_upd = dict(self.poll_snapshots.get(dev_id) or {})
                if is_deferred:
                    self._pending_display_activation.add(dev_id)
                    if prev_card:
                        snap_upd["deskCard"] = prev_card
                    else:
                        snap_upd.pop("deskCard", None)
                else:
                    self._pending_display_activation.discard(dev_id)
                    snap_upd["deskCard"] = resolved
                self.poll_snapshots[dev_id] = snap_upd
                self._rebuild_projected()
            self._broadcast("fleet", self.envelope())
            notice_text = (
                f'Queued "{resolved["title"]}" for {dev["name"]} (deferred while KVM is active)'
                if is_deferred
                else f'Pushed "{resolved["title"]}" to {dev["name"]} physical display'
            )
            return {
                "ok": True,
                "deferred": is_deferred,
                "notice": notice_text,
                "fleet": self.envelope(),
            }

        if action_type == "liveSetJiggler":
            enabled = bool(body.get("enabled", False))
            out = sess.set_jiggler(enabled, token)
            self.refresh_now(only_device_id=dev_id, include_screenshots=False, force_metadata=True)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}", "fleet": self.envelope()}

        if action_type == "liveSendWOL":
            mac = str(body.get("macAddress") or "")
            bcast = str(body.get("broadcastIP") or "") or None
            out = sess.send_wol(mac, bcast, token)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}"}

        if action_type == "liveRegionZoom":
            x = int(body.get("x", 0))
            y = int(body.get("y", 0))
            w = int(body.get("width", 360))
            h = int(body.get("height", 202))
            max_w = body.get("maxWidth")
            max_h = body.get("maxHeight")
            ok_z, val = sess.fetch_region_zoom(x, y, w, h, token)
            return {
                "ok": ok_z,
                "regionZoom": {
                    "id": dev_id,
                    "ok": ok_z,
                    "dataURL": val if ok_z else None,
                    "error": None if ok_z else val,
                    "x": x,
                    "y": y,
                    "width": w,
                    "height": h,
                    "sourceWidth": int(max_w) if max_w else None,
                    "sourceHeight": int(max_h) if max_h else None,
                },
            }

        if action_type == "liveRemoteClick":
            x = int(body.get("x", 0))
            y = int(body.get("y", 0))
            right = bool(body.get("right", False))
            double = bool(body.get("double", False))
            quiet = bool(body.get("quiet", True))
            out = sess.remote_click(x, y, right, double, token)
            if out.get("shot"):
                self._apply_shot_outcome(dev_id, out["shot"])
            note = "" if (out["ok"] and quiet) else (f"Clicked ({x}, {y}) on {dev['name']}" if out["ok"] else f"{dev['name']}: {out['message']}")
            return {"ok": out["ok"], "notice": note, "fleet": self.envelope()}

        if action_type == "liveSetOsDisplay":
            raw_disp = body.get("displayId")
            display_id = str(raw_disp) if raw_disp is not None else None
            enabled = bool(body.get("enabled", True))
            out = sess.set_os_services_video(display_id, enabled, token)
            if out["ok"]:
                time.sleep(0.5)
                self.refresh_now(only_device_id=dev_id, include_screenshots=True, force_metadata=True)
                snap = self.poll_snapshots.get(dev_id) or {}
                avail = snap.get("osServicesAvailableDisplays") or []
                if enabled and display_id == "" and snap.get("fault") == "No HDMI" and avail:
                    fb_out = sess.set_os_services_video(str(avail[0]), True, token)
                    if fb_out["ok"]:
                        out = fb_out
                        time.sleep(0.5)
                        self.refresh_now(only_device_id=dev_id, include_screenshots=True, force_metadata=True)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}", "fleet": self.envelope()}

        if action_type == "liveGuestTerminal":
            cmd = str(body.get("command") or "")
            ok_t, output = sess.guest_terminal(cmd, token)
            return {
                "ok": ok_t,
                "guestTerminal": {"id": dev_id, "ok": ok_t, "output": output},
            }

        if action_type == "livePushGuestClipboard":
            text = str(body.get("text") or "")
            out = sess.push_guest_clipboard(text, token)
            return {"ok": out["ok"], "notice": f"{dev['name']}: {out['message']}"}

        if action_type == "livePullGuestClipboard":
            ok_c, val = sess.pull_guest_clipboard(token)
            if ok_c:
                return {
                    "ok": True,
                    "clipboardText": val,
                    "notice": f"Pulled {len(val)} chars from {dev['name']} clipboard",
                }
            return {"ok": False, "notice": f"{dev['name']}: {val}"}

        return {"ok": False, "notice": f"Unsupported action: {action_type}"}


_DNS_LABEL_RE = re.compile(r"^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$")


def _is_valid_hostname(host: str) -> bool:
    if not host or len(host) > 253:
        return False
    labels = host.split(".")
    if all(lbl.isdigit() for lbl in labels):
        return False
    return all(bool(_DNS_LABEL_RE.match(lbl)) for lbl in labels)


def _is_trusted_jetkvm_host(bare: str, is_ip: bool) -> bool:
    low = bare.lower().strip("[]")
    if is_ip:
        try:
            ip_obj = ipaddress.ip_address(low)
        except ValueError:
            return False
        if isinstance(ip_obj, ipaddress.IPv4Address):
            if ip_obj in ipaddress.IPv4Network("100.64.0.0/10"):
                return True
            return ip_obj.is_private or ip_obj.is_loopback
        if ip_obj in ipaddress.IPv6Network("fd7a:115c:a1e0::/48"):
            return True
        return ip_obj.is_private or ip_obj.is_loopback
    return low == "localhost" or low.endswith(".ts.net") or low.endswith(".local")


def parse_valid_jetkvm_endpoint(raw: str) -> dict | None:
    trimmed = raw.strip()
    if not trimmed or len(trimmed) > 255:
        return None
    if any(ch.isspace() or ch in "?#@\\" for ch in trimmed):
        return None
    working = trimmed
    scheme: str | None = None
    low = working.lower()
    if low.startswith("https://"):
        scheme = "https"
        working = working[8:]
    elif low.startswith("http://"):
        scheme = "http"
        working = working[7:]
    elif "://" in working:
        return None
    if working.endswith("/"):
        working = working[:-1]
    if not working or "/" in working:
        return None

    port: int | None = None
    host_part = working
    is_ip = False
    if working.startswith("["):
        close_idx = working.find("]")
        if close_idx <= 1:
            return None
        inside = working[1:close_idx]
        if "%" in inside:
            return None
        try:
            ip_obj = ipaddress.IPv6Address(inside)
        except ValueError:
            return None
        host_part = f"[{ip_obj.compressed}]"
        is_ip = True
        rest = working[close_idx + 1 :]
        if rest:
            if not rest.startswith(":") or not rest[1:].isdigit():
                return None
            p = int(rest[1:])
            if not (1 <= p <= 65535):
                return None
            port = p
    else:
        try:
            ip_v6 = ipaddress.IPv6Address(working)
            host_part = f"[{ip_v6.compressed}]"
            is_ip = True
        except ValueError:
            if working.count(":") == 1:
                h_str, p_str = working.split(":", 1)
                if not p_str.isdigit():
                    return None
                p = int(p_str)
                if not (1 <= p <= 65535):
                    return None
                host_part = h_str.lower()
                port = p
            elif ":" in working:
                return None
            else:
                host_part = working.lower()
            parts = host_part.split(".")
            if len(parts) == 4 and all(p.isdigit() for p in parts):
                if any(len(p) > 1 and p.startswith("0") for p in parts):
                    return None
                try:
                    ipaddress.IPv4Address(host_part)
                    is_ip = True
                except ValueError:
                    return None
            elif not _is_valid_hostname(host_part):
                return None

    if not _is_trusted_jetkvm_host(host_part, is_ip):
        return None
    canonical = f"{host_part}:{port}" if port is not None else host_part
    return {"scheme": scheme, "host": host_part, "port": port, "canonical": canonical, "is_ip": is_ip}


class CommandCenterHTTPServer(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, server_address: tuple[str, int], hub: LiveFleetHub, allowed_users: set[str]) -> None:
        super().__init__(server_address, CommandCenterRequestHandler)
        self.hub = hub
        self.allowed_users = allowed_users
        self.bind_host = server_address[0]


class CommandCenterRequestHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt: str, *args: object) -> None:
        if os.environ.get("COMMAND_CENTER_QUIET") == "1":
            return
        super().log_message(fmt, *args)

    def _send_security_headers(self) -> None:
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Referrer-Policy", "no-referrer")

    def _is_allowed_server_host(self, raw_host_hdr: str) -> bool:
        hdr = raw_host_hdr.strip().lower()
        if not hdr or any(ch.isspace() or ch in "/?#@\\" for ch in hdr):
            return False
        host_only = hdr
        if hdr.startswith("["):
            close_idx = hdr.find("]")
            if close_idx <= 1:
                return False
            host_only = hdr[1:close_idx]
            rest = hdr[close_idx + 1 :]
            if rest:
                if not rest.startswith(":") or not rest[1:].isdigit():
                    return False
                if not (1 <= int(rest[1:]) <= 65535):
                    return False
        elif ":" in hdr:
            if hdr.count(":") != 1:
                return False
            host_only, p_str = hdr.split(":", 1)
            if not p_str.isdigit() or not (1 <= int(p_str) <= 65535):
                return False
        if host_only in ("127.0.0.1", "localhost", "::1"):
            return True
        bind_h = str(getattr(self.server, "bind_host", "") or "").strip().lower().strip("[]")
        if bind_h and bind_h not in ("0.0.0.0", "::") and host_only == bind_h:
            return True
        try:
            ip_obj = ipaddress.ip_address(host_only)
            if isinstance(ip_obj, ipaddress.IPv4Address):
                return ip_obj in ipaddress.IPv4Network("100.64.0.0/10") or ip_obj.is_loopback
            return ip_obj in ipaddress.IPv6Network("fd7a:115c:a1e0::/48") or ip_obj.is_loopback
        except ValueError:
            return host_only.endswith(".ts.net") and _is_valid_hostname(host_only)

    def _check_origin(self) -> bool:
        host_hdr = (self.headers.get("Host") or "").strip().lower()
        if not self._is_allowed_server_host(host_hdr):
            return False
        origin = self.headers.get("Origin")
        if not origin:
            return True
        try:
            parsed = urllib.parse.urlparse(origin)
            _ = parsed.port
        except ValueError:
            return False
        if parsed.scheme not in ("http", "https"):
            return False
        return bool(parsed.netloc and parsed.netloc.lower() == host_hdr)

    def _check_tailscale_acl(self) -> bool:
        allowed = self.server.allowed_users  # type: ignore[attr-defined]
        if not allowed:
            return True
        client_ip = self.client_address[0]
        require_hdr = os.environ.get("COMMAND_CENTER_REQUIRE_TAILSCALE_HEADER") == "1"
        if client_ip in ("127.0.0.1", "::1") and not require_hdr:
            return True
        login = (self.headers.get("Tailscale-User-Login") or "").strip().lower()
        return login in allowed

    def _send_json(self, status: int, obj: dict) -> None:
        raw = json.dumps(obj).encode("utf-8")
        self.send_response(status)
        self._send_security_headers()
        if status >= 400:
            self.close_connection = True
            self.send_header("Connection", "close")
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def do_OPTIONS(self) -> None:
        if not self._check_origin():
            self._send_json(403, {"ok": False, "error": "Cross-origin access denied"})
            return
        self.send_response(204)
        self._send_security_headers()
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self) -> None:
        if not self._check_origin():
            self._send_json(403, {"ok": False, "error": "Cross-origin access denied"})
            return
        if not self._check_tailscale_acl():
            self._send_json(403, {"ok": False, "error": "Tailscale identity not authorized"})
            return

        parsed = urllib.parse.urlparse(self.path)
        path = parsed.path
        hub: LiveFleetHub = self.server.hub  # type: ignore[attr-defined]

        if path in ("/api/status", "/api/health"):
            self._send_json(200, hub.status_report())
            return

        if path == "/api/fleet":
            hub.touch_viewer()
            self._send_json(200, hub.envelope())
            return

        if path == "/api/events":
            self._serve_sse(hub)
            return

        if path.startswith("/api/"):
            self._send_json(404, {"ok": False, "error": "Unknown API endpoint"})
            return

        self._serve_static(path)

    def do_POST(self) -> None:
        if not self._check_origin():
            self._send_json(403, {"ok": False, "error": "Cross-origin access denied"})
            return
        if not self._check_tailscale_acl():
            self._send_json(403, {"ok": False, "error": "Tailscale identity not authorized"})
            return

        parsed = urllib.parse.urlparse(self.path)
        if parsed.path != "/api/action":
            self._send_json(404, {"ok": False, "error": "Unknown API endpoint"})
            return

        hub: LiveFleetHub = self.server.hub  # type: ignore[attr-defined]
        req_tok = (self.headers.get("X-Command-Center-Token") or "").strip()
        if not req_tok or not secrets.compare_digest(req_tok, hub.action_token):
            self._send_json(403, {"ok": False, "error": "Invalid or missing Command Center token"})
            return

        try:
            length = int(self.headers.get("Content-Length") or 0)
        except ValueError:
            self._send_json(400, {"ok": False, "error": "Invalid Content-Length header"})
            return
        if length <= 0 or length > 262144:
            self._send_json(400, {"ok": False, "error": "Invalid payload size"})
            return
        raw = self.rfile.read(length)
        try:
            body = json.loads(raw.decode("utf-8"))
            if not isinstance(body, dict):
                raise ValueError("JSON object required")
        except Exception:
            self._send_json(400, {"ok": False, "error": "Malformed JSON body"})
            return

        idem_key = (self.headers.get("X-Idempotency-Key") or "").strip() or None
        result = hub.handle_action(body, idem_key=idem_key)
        self._send_json(200, result)

    def _serve_sse(self, hub: LiveFleetHub) -> None:
        self.send_response(200)
        self._send_security_headers()
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Cache-Control", "no-cache, no-transform")
        self.send_header("Connection", "keep-alive")
        self.send_header("X-Accel-Buffering", "no")
        self.end_headers()

        sub = hub.subscribe()
        try:
            while True:
                try:
                    event_name, payload = sub.get(timeout=15.0)
                    wire = f"event: {event_name}\ndata: {json.dumps(payload)}\n\n".encode("utf-8")
                    self.wfile.write(wire)
                    self.wfile.flush()
                except queue.Empty:
                    self.wfile.write(b": keepalive\n\n")
                    self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass
        finally:
            hub.unsubscribe(sub)

    def _serve_static(self, raw_path: str) -> None:
        rel = raw_path.lstrip("/") or "index.html"
        target = (UI_DIR / rel).resolve()
        try:
            target.relative_to(UI_DIR.resolve())
        except ValueError:
            self._send_json(403, {"ok": False, "error": "Forbidden"})
            return
        if target.is_dir():
            target = target / "index.html"
        if not target.is_file():
            self._send_json(404, {"ok": False, "error": "Not found"})
            return

        ext = target.suffix.lower()
        ctype = MIME_OVERRIDES.get(ext) or mimetypes.guess_type(str(target))[0] or "application/octet-stream"
        data = target.read_bytes()
        if target.name == "index.html":
            hub: LiveFleetHub = self.server.hub  # type: ignore[attr-defined]
            meta_tag = f'<meta name="cc-action-token" content="{hub.action_token}">\n'.encode("utf-8")
            if b"</head>" in data:
                data = data.replace(b"</head>", meta_tag + b"</head>", 1)
        accept_enc = (self.headers.get("Accept-Encoding") or "").lower()
        use_gzip = "gzip" in accept_enc and ext in (".html", ".css", ".js", ".mjs", ".svg", ".json", ".webmanifest")
        if use_gzip:
            data = gzip.compress(data, compresslevel=6)
        self.send_response(200)
        self._send_security_headers()
        self.send_header("Content-Type", ctype)
        if use_gzip:
            self.send_header("Content-Encoding", "gzip")
            self.send_header("Vary", "Accept-Encoding")
        cache = "public, max-age=604800" if ext in (".svg", ".webp", ".png", ".mjs") else "no-cache"
        self.send_header("Cache-Control", cache)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def run_self_test() -> None:
    os.environ["COMMAND_CENTER_QUIET"] = "1"
    mac = extract_hardware_mac("jetkvm-a4cf1299b001")
    assert mac == "A4:CF:12:99:B0:01", f"unexpected MAC: {mac}"
    assert extract_hardware_mac("mac-mini") is None

    sample_ts = {
        "MagicDNSSuffix": "dog-basilisk.ts.net",
        "Peer": {
            "k1": {
                "HostName": "mac-mini",
                "DNSName": "mac-mini.dog-basilisk.ts.net.",
                "OS": "macOS",
                "TailscaleIPs": ["100.101.20.11"],
                "Online": True,
                "CurAddr": "192.168.1.11:41641",
                "Relay": "ord",
            },
            "k2": {
                "HostName": "jetkvm-a4cf1299b001",
                "DNSName": "mac-mini-kvm.dog-basilisk.ts.net.",
                "OS": "",
                "TailscaleIPs": ["100.101.20.12"],
                "Online": True,
                "CurAddr": "192.168.1.12:41641",
                "Relay": "ord",
            },
            "k3": {
                "HostName": "alexandria",
                "DNSName": "alexandria.dog-basilisk.ts.net.",
                "OS": "linux",
                "TailscaleIPs": ["100.101.20.21"],
                "Online": True,
                "CurAddr": "",
                "Relay": "nyc",
            },
            "k4": {
                "HostName": "jetkvm-a4cf1299b002",
                "DNSName": "alexandria-kvm.dog-basilisk.ts.net.",
                "OS": "",
                "TailscaleIPs": ["100.101.20.22"],
                "Online": True,
                "CurAddr": "",
                "Relay": "nyc",
            },
        },
    }
    suffix, kvms = parse_tailscale_status_json(json.dumps(sample_ts))
    assert suffix == "dog-basilisk.ts.net"
    assert len(kvms) == 2
    by_id = {k["id"]: k for k in kvms}
    assert by_id["mac-mini-kvm"]["defaultScreen"] == "mac"
    assert by_id["mac-mini-kvm"]["pairedSSHHost"] == "mac-mini.dog-basilisk.ts.net"
    assert by_id["alexandria-kvm"]["defaultScreen"] == "unraid"
    assert by_id["alexandria-kvm"]["pairedSSHHost"] == "root@alexandria.dog-basilisk.ts.net"

    fake_jpeg = b"\xff\xd8\xff\xe0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00\xff\xd9"
    mock_calls: list[str] = []

    local_auth_state = {"isSetup": True, "password": "stub-local-pw-do-not-leak"}

    class StubMiniHandler(BaseHTTPRequestHandler):
        def log_message(self, fmt: str, *args: object) -> None:
            return

        def do_GET(self) -> None:
            if self.path == "/device/status":
                raw = json.dumps({"isSetup": local_auth_state["isSetup"]}).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            if self.path == "/device":
                if local_auth_state["password"]:
                    self.send_response(401)
                    self.end_headers()
                    self.wfile.write(b'{"error":"Authentication required"}')
                else:
                    raw = b'{"id":"mini-01","authMode":"noPassword"}'
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(raw)))
                    self.end_headers()
                    self.wfile.write(raw)
                return
            if self.headers.get("Authorization") != "Bearer jk_unit_stub_secret":
                self.send_response(401)
                self.end_headers()
                self.wfile.write(b'{"error":{"code":-32001,"message":"Invalid token"}}')
                return
            mock_calls.append(self.path)
            if self.path == "/api/display/card":
                raw = json.dumps(
                    {
                        "available": True,
                        "elapsed_sec": 6,
                        "card": {
                            "layout": "pulse",
                            "activate": False,
                            "ttl_sec": 45,
                            "age_sec": 0,
                            "telemetry": {"cpu": 22.5, "ram": 58.0, "down": 3.1, "up": 0.9, "agents": 0, "calls": 0},
                        },
                    }
                ).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            self.send_response(200)
            self.send_header("Content-Type", "image/jpeg")
            self.send_header("Content-Length", str(len(fake_jpeg)))
            self.end_headers()
            self.wfile.write(fake_jpeg)

        def do_PUT(self) -> None:
            ln = int(self.headers.get("Content-Length") or 0)
            req = json.loads(self.rfile.read(ln).decode("utf-8"))
            if self.path == "/auth/password-local" and self.headers.get("Cookie") == "authToken=ok":
                if req.get("oldPassword") == local_auth_state["password"]:
                    local_auth_state["password"] = str(req.get("newPassword") or "")
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(b"{}")
                    return
            self.send_response(401)
            self.end_headers()
            self.wfile.write(b'{"error":"Invalid password"}')

        def do_DELETE(self) -> None:
            ln = int(self.headers.get("Content-Length") or 0)
            req = json.loads(self.rfile.read(ln).decode("utf-8"))
            if self.path == "/auth/local-password" and self.headers.get("Cookie") == "authToken=ok":
                if req.get("password") == local_auth_state["password"]:
                    local_auth_state["password"] = ""
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(b"{}")
                    return
            self.send_response(401)
            self.end_headers()
            self.wfile.write(b'{"error":"Invalid password"}')

        def do_POST(self) -> None:
            if self.path == "/auth/login-local":
                ln = int(self.headers.get("Content-Length") or 0)
                req = json.loads(self.rfile.read(ln).decode("utf-8"))
                if req.get("password") == local_auth_state["password"]:
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Set-Cookie", "authToken=ok; Path=/; HttpOnly")
                    self.end_headers()
                    self.wfile.write(b"{}")
                else:
                    self.send_response(401)
                    self.end_headers()
                    self.wfile.write(b'{"error":"Invalid password"}')
                return
            if self.path == "/auth/password-local":
                ln = int(self.headers.get("Content-Length") or 0)
                req = json.loads(self.rfile.read(ln).decode("utf-8"))
                local_auth_state["password"] = str(req.get("password") or "")
                self.send_response(201)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(b"{}")
                return
            if self.headers.get("Authorization") != "Bearer jk_unit_stub_secret":
                self.send_response(401)
                self.end_headers()
                self.wfile.write(b'{"error":{"code":-32001,"message":"Invalid token"}}')
                return
            ln = int(self.headers.get("Content-Length") or 0)
            req = json.loads(self.rfile.read(ln).decode("utf-8"))
            if self.path == "/api/display/card":
                mock_calls.append(f"/api/display/card:{req.get('title')}:{req.get('activate')}")
                raw = json.dumps({"ok": True}).encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            method = req.get("method")
            mock_calls.append(f"{self.path}:{method}")
            if self.path == "/api/mcp":
                if method == "tools/list":
                    res = {"result": {"tools": [{"name": "screenshot"}, {"name": "press_key"}, {"name": "call_method"}]}}
                else:
                    tool_name = (req.get("params") or {}).get("name")
                    tool_args = (req.get("params") or {}).get("arguments") or {}
                    if tool_name == "drag":
                        assert set(("from_x", "from_y", "to_x", "to_y")).issubset(tool_args.keys()), f"invalid drag args: {tool_args}"
                        assert "x1" not in tool_args, f"legacy drag key leaked: {tool_args}"
                    elif tool_name == "scroll":
                        assert tool_args.get("direction") in ("up", "down", "left", "right"), f"invalid scroll direction: {tool_args}"
                        assert 1 <= int(tool_args.get("amount", 0)) <= 30, f"invalid scroll amount: {tool_args}"
                        assert "dx" not in tool_args and "dy" not in tool_args, f"legacy scroll key leaked: {tool_args}"
                    if tool_name == "host_status":
                        hs_text = json.dumps(
                            {
                                "snapshot": {
                                    "cpuPct": 22.5,
                                    "memUsedBytes": 6200000000,
                                    "memTotalBytes": 16000000000,
                                    "load1m": 1.4,
                                    "thermal": {"state": 0},
                                    "power": {"onAc": True},
                                    "sessionLocked": False,
                                    "sensitiveContext": False,
                                }
                            }
                        )
                        res = {"result": {"isError": False, "content": [{"type": "text", "text": hs_text}]}}
                    else:
                        res = {"result": {"isError": False, "content": [{"type": "text", "text": f"ran {tool_name}"}]}}
            else:
                rpc_table = {
                    "getVideoState": {
                        "ready": True,
                        "streaming": 1,
                        "width": 1920,
                        "height": 1080,
                        "fps": 30,
                        "guestTerminal": True,
                        "guestClipboard": {"os": "macos", "read": True, "write": True},
                        "osServices": {"connected": True, "status": True, "video": False, "sender": {"version": "0.5.25", "displays": ["1", "3"]}},
                    },
                    "getUSBState": "configured",
                    "getDeviceHealth": {"uptimeSeconds": 90061, "resetReason": "power_on", "wifiRssi": -51},
                    "getActivityState": {
                        "viewer": {"connected": True, "source": "tailscale", "peer": "100.64.0.1", "connectedMs": 12000},
                        "network": {"txBps": 245000, "rxBps": 18000},
                        "storageAudit": {"cardAvailable": True, "enabled": True, "fileBytes": 4096},
                        "lastAgent": "jetkvm-command-center",
                        "agents": [
                            {"agent": "jetkvm-command-center", "model": "", "role": "Admin", "action": "getDeviceHealth", "input": False, "inFlight": False}
                        ],
                    },
                    "getAuditLedger": {"chain": {"cardAvailable": True, "chainIntact": True, "verifiedLines": 12}, "events": []},
                    "getLocalVersion": {"appVersion": "0.5.25", "sku": "jetkvm-mini-wireless"},
                    "getDeviceCapabilities": ["tailscale_only"],
                    "getDeviceID": "mini-01",
                    "getKeyboardLayout": "en-US",
                    "getJigglerState": False,
                    "getWakeOnLanDevices": [{"name": "Mac mini", "macAddress": "AA:BB:CC:DD:EE:FF"}],
                    "getNetworkState": {"ipv4_address": "192.168.1.50", "interface_name": "wlan0", "mac_address": "a4:cf:12:99:b0:01"},
                    "getWifiSettings": {"connected": True, "ssid": "LabNet", "rssi": -51},
                    "getWifiAccessPoint": {"enabled": False, "active": False, "stations": 0},
                    "getCloudState": {"connected": False},
                    "getDisplayRotation": {"rotation": "270"},
                    "getBacklightSettings": {"max_brightness": 35, "dim_after": 0, "off_after": 0},
                    "getUsbDebuggingState": {"active": False},
                    "getLocalAccess": {"enabled": False, "remoteSession": True},
            "getTailscaleOnlyAccess": {"enabled": True},
                    "getOsServicesSettings": {"video_enabled": False, "capture_display": "1"},
                    "getVirtualMediaState": {"filename": None},
                    "listStorageFiles": {"files": [{"filename": "macos-recovery.img", "size": 104857600}]},
                    "guestClipboardGet": {"status": "ok", "text": "clip-ok"},
                    "getMqttSettings": {"enabled": True, "broker": "mqtt://ha.lan", "port": 1883, "password": "mqtt-broker-secret-do-not-leak"},
                    "getMqttStatus": {"connected": True, "error": ""},
                    "getTLSState": {"mode": "custom", "certificate": "CERT-PEM", "privateKey": "KEY-SECRET-DO-NOT-LEAK"},
                    "getStreamQualityFactor": 1.0,
                    "setStreamQualityFactor": {},
                }
                res = {"result": rpc_table.get(method, {})}
            raw = json.dumps(res).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

    stub_srv = ThreadingHTTPServer(("127.0.0.1", 0), StubMiniHandler)
    stub_port = stub_srv.server_address[1]
    threading.Thread(target=stub_srv.serve_forever, daemon=True).start()

    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        fix_file = tmp_dir / "ts.json"
        fix_file.write_text(json.dumps({"MagicDNSSuffix": "dog-basilisk.ts.net", "Peer": {}}), "utf-8")

        hub = LiveFleetHub(
            state_dir=tmp_dir / "state",
            tailscale_fixture=str(fix_file),
            use_macos_keychain=False,
            start_background=False,
        )
        web_srv = CommandCenterHTTPServer(("127.0.0.1", 0), hub, allowed_users=set())
        web_port = web_srv.server_address[1]
        threading.Thread(target=web_srv.serve_forever, daemon=True).start()

        try:
            conn = http.client.HTTPConnection("127.0.0.1", web_port, timeout=5)
            conn.request("OPTIONS", "/api/status", headers={"Origin": "https://evil.example"})
            bad_resp = conn.getresponse()
            bad_resp.read()
            assert bad_resp.status == 403, f"expected 403 on hostile origin, got {bad_resp.status}"

            conn.request("GET", "/api/status", headers={"Host": f"evil.example:{web_port}"})
            rebind_resp = conn.getresponse()
            rebind_resp.read()
            assert rebind_resp.status == 403, f"expected 403 on DNS rebinding Host, got {rebind_resp.status}"

            conn.request("GET", "/api/status", headers={"Origin": "http://[::1"})
            bad_orig = conn.getresponse()
            bad_orig.read()
            assert bad_orig.status == 403, f"expected 403 on malformed Origin, got {bad_orig.status}"

            conn.request("GET", "/")
            idx_resp = conn.getresponse()
            idx_html = idx_resp.read().decode("utf-8")
            assert idx_resp.status == 200 and f'content="{hub.action_token}"' in idx_html

            act_hdrs = {"Content-Type": "application/json", "X-Command-Center-Token": hub.action_token}

            conn.request("POST", "/api/action", body=b'{"type":"liveRefresh"}', headers={"Content-Type": "application/json"})
            no_tok_resp = conn.getresponse()
            no_tok_resp.read()
            assert no_tok_resp.status == 403, f"expected 403 without action token, got {no_tok_resp.status}"

            conn_bad = http.client.HTTPConnection("127.0.0.1", web_port, timeout=5)
            conn_bad.request("POST", "/api/action", body=None, headers={**act_hdrs, "Content-Length": "abc"})
            bad_len = conn_bad.getresponse()
            bad_len.read()
            conn_bad.close()
            assert bad_len.status == 400, f"expected 400 on non-numeric Content-Length, got {bad_len.status}"

            for bad_body in (
                {"type": "liveAddManual", "host": "bad host", "name": "Bad"},
                {"type": "liveAddManual", "host": "ftp://100.64.0.5", "name": "Bad"},
                {"type": "liveAddManual", "host": "100.64.0.5:99999", "name": "Bad"},
                {"type": "liveAddManual", "host": "evil.example", "name": "Bad"},
                {"type": "liveAddManual", "host": "100.64.0.5", "token": "op://Vault/Item/field"},
            ):
                conn.request("POST", "/api/action", body=json.dumps(bad_body).encode("utf-8"), headers=act_hdrs)
                br = json.loads(conn.getresponse().read().decode("utf-8"))
                assert br["ok"] is False, f"expected rejection for {bad_body}, got {br}"

            add_payload = json.dumps(
                {
                    "type": "liveAddManual",
                    "name": "Stub Mini",
                    "host": f"http://127.0.0.1:{stub_port}",
                    "screen": "mac",
                    "model": "JetKVM Mini",
                    "ssh": "mac-mini.dog-basilisk.ts.net",
                    "token": "jk_unit_stub_secret",
                }
            ).encode("utf-8")
            conn.request(
                "POST",
                "/api/action",
                body=add_payload,
                headers={**act_hdrs, "X-Idempotency-Key": "idem-1"},
            )
            r1 = conn.getresponse()
            body_text = r1.read().decode("utf-8")
            assert r1.status == 200
            assert "jk_unit_stub_secret" not in body_text, "token leaked in action response"
            parsed_r1 = json.loads(body_text)
            assert parsed_r1["ok"] is True
            devs = parsed_r1["fleet"]["devices"]
            assert len(devs) == 1
            d0 = devs[0]
            assert d0["resolutionLabel"] == "1920 × 1080"
            assert d0["wifiSSID"] == "LabNet"
            assert d0["tokenRole"] == "Admin"
            assert d0["tokenSource"] == "Local Vault"
            assert d0["liveImage"].startswith("data:image/jpeg;base64,")

            calls_before = len(mock_calls)
            conn.request(
                "POST",
                "/api/action",
                body=add_payload,
                headers={**act_hdrs, "X-Idempotency-Key": "idem-1"},
            )
            r_dup = conn.getresponse()
            r_dup.read()
            assert r_dup.status == 200
            assert len(mock_calls) == calls_before, "idempotency key did not short-circuit duplicate POST"

            conn.request("GET", "/api/status")
            st_resp = conn.getresponse()
            st_raw = st_resp.read().decode("utf-8")
            assert "jk_unit_stub_secret" not in st_raw
            st_obj = json.loads(st_raw)
            assert isinstance(st_obj.get("checks"), list) and len(st_obj["checks"]) >= 3
            assert all(c["level"] == "ok" for c in st_obj["checks"]), f"unexpected status checks: {st_obj}"

            term_payload = json.dumps(
                {"type": "liveGuestTerminal", "id": d0["id"], "command": "uptime"}
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=term_payload, headers=act_hdrs)
            tr = json.loads(conn.getresponse().read().decode("utf-8"))
            assert tr["ok"] is True and "ran terminal" in tr["guestTerminal"]["output"]

            clip_payload = json.dumps({"type": "livePullGuestClipboard", "id": d0["id"]}).encode("utf-8")
            conn.request("POST", "/api/action", body=clip_payload, headers=act_hdrs)
            cr = json.loads(conn.getresponse().read().decode("utf-8"))
            assert cr["ok"] is True and cr["clipboardText"] == "clip-ok"

            mqtt_cat = json.dumps({"type": "liveLoadCategory", "id": d0["id"], "category": "mqtt"}).encode("utf-8")
            conn.request("POST", "/api/action", body=mqtt_cat, headers=act_hdrs)
            mqtt_raw = conn.getresponse().read().decode("utf-8")
            assert "mqtt-broker-secret-do-not-leak" not in mqtt_raw, "MQTT password leaked in category load"
            mqtt_obj = json.loads(mqtt_raw)
            assert mqtt_obj["deviceSettings"]["values"]["getMqttSettings"]["passwordConfigured"] is True

            acc_cat = json.dumps({"type": "liveLoadCategory", "id": d0["id"], "category": "access"}).encode("utf-8")
            conn.request("POST", "/api/action", body=acc_cat, headers=act_hdrs)
            acc_raw = conn.getresponse().read().decode("utf-8")
            assert "KEY-SECRET-DO-NOT-LEAK" not in acc_raw, "TLS private key leaked in category load"
            acc_obj = json.loads(acc_raw)
            assert acc_obj["deviceSettings"]["values"]["localAuth"]["authMode"] == "password"
            assert acc_obj["deviceSettings"]["values"]["getTLSState"]["privateKeyConfigured"] is True

            rpc_ok_payload = json.dumps(
                {
                    "type": "liveCallRpc",
                    "id": d0["id"],
                    "method": "setStreamQualityFactor",
                    "params": {"factor": 1.5},
                    "label": "Updated stream quality factor",
                    "refreshCategory": "video",
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=rpc_ok_payload, headers=act_hdrs)
            rpc_ok = json.loads(conn.getresponse().read().decode("utf-8"))
            assert rpc_ok["ok"] is True and rpc_ok["deviceSettings"]["category"] == "video"

            rpc_deny_payload = json.dumps(
                {"type": "liveCallRpc", "id": d0["id"], "method": "createApiToken", "params": {}}
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=rpc_deny_payload, headers=act_hdrs)
            rpc_deny = json.loads(conn.getresponse().read().decode("utf-8"))
            assert rpc_deny["ok"] is False and "not permitted" in rpc_deny["rpcResult"]["error"]

            pw_upd = json.dumps(
                {
                    "type": "liveLocalAuth",
                    "id": d0["id"],
                    "op": "update",
                    "oldPassword": "stub-local-pw-do-not-leak",
                    "newPassword": "rotated-pw-do-not-leak",
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=pw_upd, headers=act_hdrs)
            pw_upd_raw = conn.getresponse().read().decode("utf-8")
            assert "rotated-pw-do-not-leak" not in pw_upd_raw
            assert json.loads(pw_upd_raw)["ok"] is True

            pw_del = json.dumps(
                {"type": "liveLocalAuth", "id": d0["id"], "op": "delete", "password": "rotated-pw-do-not-leak"}
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=pw_del, headers=act_hdrs)
            pw_del_obj = json.loads(conn.getresponse().read().decode("utf-8"))
            assert pw_del_obj["ok"] is True and pw_del_obj["localAuth"]["state"]["authMode"] == "noPassword"

            drag_payload = json.dumps(
                {"type": "liveRemoteDrag", "id": d0["id"], "x1": 10, "y1": 20, "x2": 300, "y2": 220}
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=drag_payload, headers=act_hdrs)
            assert json.loads(conn.getresponse().read().decode("utf-8"))["ok"] is True

            scroll_payload = json.dumps(
                {"type": "liveRemoteScroll", "id": d0["id"], "x": 200, "y": 200, "dx": 0, "dy": -3}
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=scroll_payload, headers=act_hdrs)
            assert json.loads(conn.getresponse().read().decode("utf-8"))["ok"] is True

            card_payload = json.dumps(
                {
                    "type": "livePushDisplayCard",
                    "id": d0["id"],
                    "mode": "composite",
                    "faceId": "composite",
                    "recipe": {
                        "preset": "composite:custom",
                        "title": "Stub Live",
                        "tone": 0,
                        "primaryPoint": "kvm:res",
                        "sparkSource": "kvm:rtt",
                        "rows": [
                            {"point": "kvm:wifi", "label": ""},
                            {"point": "kvm:usb", "label": ""},
                            {"point": "kvm:fw", "label": ""},
                        ],
                    },
                    "card": {},
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=card_payload, headers=act_hdrs)
            card_resp = json.loads(conn.getresponse().read().decode("utf-8"))
            assert card_resp["ok"] is True
            pushed_dc = card_resp["fleet"]["devices"][0]["deskCard"]
            assert pushed_dc["title"] == "Stub Live"
            assert pushed_dc["value"] == "1920 × 1080"
            assert pushed_dc["rows"] == [["Wi-Fi", "LabNet -51dB"], ["USB HID", "HID ready"], ["Firmware", "0.5.25"]]
            assert "/api/display/card:Stub Live:True" in mock_calls

            save_snippet_payload = json.dumps(
                {
                    "type": "liveSaveSettings",
                    "id": d0["id"],
                    "token": 'claude mcp add --transport http stub http://stub/api/mcp --header "Authorization: Bearer jk_unit_stub_secret"',
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=save_snippet_payload, headers=act_hdrs)
            save_snippet_raw = conn.getresponse().read().decode("utf-8")
            assert "jk_unit_stub_secret" not in save_snippet_raw, "token leaked in saveSettings response"
            save_snippet_obj = json.loads(save_snippet_raw)
            assert save_snippet_obj["ok"] is True and "Admin access verified" in save_snippet_obj["notice"]
            assert save_snippet_obj["fleet"]["devices"][0]["tokenRole"] == "Admin"
            assert save_snippet_obj["fleet"]["devices"][0]["liveAgents"] == [], "internal daemon agent leaked into liveAgents"
            assert save_snippet_obj["fleet"]["devices"][0]["viewerConnected"] is True
            assert save_snippet_obj["fleet"]["devices"][0]["activityFresh"] is True
            assert save_snippet_obj["fleet"]["devices"][0]["osServicesStatusReady"] is True
            assert save_snippet_obj["fleet"]["devices"][0]["hostCpuPct"] == 22.5
            assert save_snippet_obj["fleet"]["devices"][0]["hostMemPct"] == 39
            assert "/api/display/card" in mock_calls
            parsed_dc = _parse_device_display_card(
                {
                    "available": True,
                    "elapsed_sec": 6,
                    "card": {"layout": "pulse", "ttl_sec": 45, "age_sec": 0, "telemetry": {"cpu": 22.5, "ram": 58.0}},
                },
                "Mac mini",
            )
            assert parsed_dc is not None and parsed_dc["layout"] == "pulse" and parsed_dc["ageSec"] == 6 and parsed_dc["mode"] == "macface"
            host_recipe = hub._evaluate_widget_recipe(
                {
                    "preset": "composite:custom",
                    "title": "Host Svc 7",
                    "tone": 0,
                    "primaryPoint": "host:cpu",
                    "sparkSource": "kvm:rtt",
                    "rows": [{"point": "host:ram", "label": ""}, {"point": "host:load", "label": ""}, {"point": "host:lock", "label": ""}],
                },
                save_snippet_obj["fleet"]["devices"][0],
                {},
                "composite",
                "composite",
            )
            assert host_recipe["value"] == "22%"
            assert host_recipe["rows"] == [["Host RAM", "39%"], ["Load 1m", "1.4"], ["Session", "Unlocked"]]
            assert save_snippet_obj["fleet"]["devices"][0]["viewerSource"] == "tailscale"
            assert save_snippet_obj["fleet"]["devices"][0]["viewerPeer"] == "100.64.0.1"
            assert save_snippet_obj["fleet"]["devices"][0]["viewerConnectedMs"] == 12000
            assert save_snippet_obj["fleet"]["devices"][0]["uptimeSeconds"] == 90061
            assert save_snippet_obj["fleet"]["devices"][0]["netTxBps"] == 245000

            health_card_payload = json.dumps(
                {
                    "type": "livePushDisplayCard",
                    "id": d0["id"],
                    "mode": "composite",
                    "faceId": "custom",
                    "recipe": {
                        "preset": "composite:custom",
                        "title": "Health Live",
                        "tone": 0,
                        "primaryPoint": "kvm:uptime",
                        "sparkSource": "kvm:net",
                        "rows": [
                            {"point": "kvm:net", "label": ""},
                            {"point": "kvm:jiggler", "label": ""},
                            {"point": "kvm:reset", "label": ""},
                        ],
                    },
                    "card": {},
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=health_card_payload, headers=act_hdrs)
            h_resp = json.loads(conn.getresponse().read().decode("utf-8"))
            assert h_resp["ok"] is True
            h_dc = h_resp["fleet"]["devices"][0]["deskCard"]
            assert h_dc["value"] == "1d 1h"
            assert h_dc["rows"] == [["Traffic", "257 KB/s"], ["Jiggler", "Off"], ["Boot", "Power-on"]]
            assert len(h_dc["bars"]) >= 1

            mac_payload = json.dumps(
                {
                    "type": "livePushDisplayCard",
                    "id": d0["id"],
                    "mode": "macface",
                    "faceId": "pulse",
                    "card": {
                        "title": "Pulse",
                        "value": "42% CPU",
                        "layout": "pulse",
                        "telemetry": {"cpu": 42, "ram": 68, "down": 12.4, "up": 2.8, "agents": 2, "calls": 22},
                    },
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=mac_payload, headers=act_hdrs)
            m_resp = json.loads(conn.getresponse().read().decode("utf-8"))
            assert m_resp["ok"] is True
            m_dc = m_resp["fleet"]["devices"][0]["deskCard"]
            assert m_dc["layout"] == "pulse"
            assert m_dc["telemetry"]["cpu"] == 42.0
            assert m_dc["telemetry"]["down"] == 12.4
            assert m_dc["telemetry"]["calls"] == 22

            unraid_payload = json.dumps(
                {
                    "type": "livePushDisplayCard",
                    "id": d0["id"],
                    "mode": "unraidface",
                    "faceId": "unraid_array_bay",
                    "card": {
                        "title": "Array Bay",
                        "value": "82% Array",
                        "layout": "unraid_array_bay",
                        "telemetry": {"host": "Alexandria", "cpu": 12, "ram": 56, "used_tb": 89.8, "total_tb": 109.1, "capacity": 82, "running": 47, "total": 82},
                    },
                }
            ).encode("utf-8")
            conn.request("POST", "/api/action", body=unraid_payload, headers=act_hdrs)
            u_resp = json.loads(conn.getresponse().read().decode("utf-8"))
            assert u_resp["ok"] is True
            u_dc = u_resp["fleet"]["devices"][0]["deskCard"]
            assert u_dc["layout"] == "unraid_array_bay"
            assert u_dc["telemetry"]["running"] == 47
            assert u_dc["ttlSec"] == 900

            orig_refresh = hub.refresh_now
            hub.refresh_now = lambda **kw: None
            try:
                for ip_h in ("100.64.0.5", "100.99.0.6"):
                    conn.request(
                        "POST",
                        "/api/action",
                        body=json.dumps({"type": "liveAddManual", "host": ip_h, "name": ip_h}).encode("utf-8"),
                        headers=act_hdrs,
                    )
                    ar = json.loads(conn.getresponse().read().decode("utf-8"))
                    assert ar["ok"] is True
                man_ids = {m["id"] for m in hub.manual_entries}
                assert "100-64-0-5" in man_ids and "100-99-0-6" in man_ids, man_ids
            finally:
                hub.refresh_now = orig_refresh

            orig_exec = hub._execute_action
            exec_count = 0
            exec_gate = threading.Event()
            exec_entered = threading.Event()
            def _slow_exec(b: dict) -> dict:
                nonlocal exec_count
                exec_count += 1
                exec_entered.set()
                exec_gate.wait(timeout=2.0)
                return {"ok": True, "n": exec_count}
            hub._execute_action = _slow_exec  # type: ignore[method-assign]
            try:
                res_pair: list[dict] = []
                t_a = threading.Thread(target=lambda: res_pair.append(hub.handle_action({"type": "noop"}, "conc-k1")))
                t_b = threading.Thread(target=lambda: res_pair.append(hub.handle_action({"type": "noop"}, "conc-k1")))
                t_a.start()
                exec_entered.wait(timeout=2.0)
                t_b.start()
                time.sleep(0.05)
                exec_gate.set()
                t_a.join(timeout=3.0)
                t_b.join(timeout=3.0)
                assert exec_count == 1 and len(res_pair) == 2 and res_pair[0] == res_pair[1], (exec_count, res_pair)
            finally:
                hub._execute_action = orig_exec  # type: ignore[method-assign]

            sess_test = hub.sessions[d0["host"]]
            orig_rpc = sess_test._call_rpc_unlocked
            def _fail_act(method: str, tok: str, params=None):
                if method == "getActivityState":
                    return False, None, {"httpStatus": 503, "message": "busy"}
                return orig_rpc(method, tok, params)
            sess_test._call_rpc_unlocked = _fail_act  # type: ignore[method-assign]
            try:
                stale_snap = sess_test.poll("jk_unit_stub_secret", include_screenshot=False, force_metadata=False)
                assert stale_snap["activityFresh"] is False
                assert stale_snap["viewerConnected"] is False
                assert stale_snap["liveAgents"] == []
            finally:
                sess_test._call_rpc_unlocked = orig_rpc  # type: ignore[method-assign]
            assert _is_background_actor("jetkvm-desk-hub", "antigravity-admin", "screenshot", False, "antigravity") is False
            assert _is_background_actor("jetkvm-desk-hub", "macbook", "getDeviceHealth", False, "") is False
            assert _is_background_actor("", "mac-mini-poller", "screenshot", False, "daemon") is True
            assert _is_background_actor("jetkvm-desk-hub", "jetkvm-desk-hub", "display_card", False, "daemon") is True
            conn.close()
        finally:
            web_srv.shutdown()
            stub_srv.shutdown()
            hub.stop()

    print("serve.py --self-test passed (Tailscale parser, single-flight RPC/MCP, idempotency, CORS/Origin guard, zero secret leak)")


def main() -> None:
    parser = argparse.ArgumentParser(description="JetKVM Command Center multi-OS WebUI daemon")
    parser.add_argument("--host", default=os.environ.get("COMMAND_CENTER_HOST", "127.0.0.1"))
    parser.add_argument("--port", type=int, default=int(os.environ.get("COMMAND_CENTER_PORT", "7890")))
    parser.add_argument(
        "--state-dir",
        default=os.environ.get(
            "COMMAND_CENTER_STATE_DIR",
            str(Path.home() / ".config" / "jetkvm-command-center"),
        ),
    )
    parser.add_argument("--tailscale-fixture", default=os.environ.get("COMMAND_CENTER_TAILSCALE_FIXTURE"))
    parser.add_argument("--no-keychain", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    if args.self_test:
        run_self_test()
        return

    raw_allowed = os.environ.get("COMMAND_CENTER_ALLOWED_USERS", "")
    allowed_users = {u.strip().lower() for u in raw_allowed.split(",") if u.strip()}

    hub = LiveFleetHub(
        state_dir=Path(args.state_dir),
        tailscale_fixture=args.tailscale_fixture,
        use_macos_keychain=False,
        start_background=True,
    )
    server = CommandCenterHTTPServer((args.host, args.port), hub, allowed_users=allowed_users)
    print(f"JetKVM Command Center WebUI listening on http://{args.host}:{args.port}/")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.shutdown()
        hub.stop()


if __name__ == "__main__":
    main()
