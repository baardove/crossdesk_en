#!/usr/bin/env python3
"""Lightweight Call-Home queue server for CrossDesk Quick-Support hosts."""

from __future__ import annotations

import hmac
import json
import os
import signal
import sys
import threading
import time
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any
from urllib.parse import urlparse


class SupportQueueStore:
    def __init__(self, ttl_seconds: int = 35) -> None:
        self._ttl_seconds = max(1, ttl_seconds)
        self._lock = threading.Lock()
        self._entries: dict[str, dict[str, Any]] = {}

    def _prune_locked(self, now: float) -> None:
        expired = [
            key
            for key, entry in self._entries.items()
            if now - entry["last_seen"] > self._ttl_seconds
        ]
        for key in expired:
            del self._entries[key]

    def upsert(self, payload: dict[str, Any]) -> dict[str, Any]:
        device_id = str(payload.get("device_id", "")).strip()
        if not device_id or len(device_id) > 64:
            raise ValueError("device_id is required")

        now = time.time()
        with self._lock:
            self._prune_locked(now)
            existing = self._entries.get(device_id)
            first_seen = existing["first_seen"] if existing else now
            record = {
                "device_id": device_id,
                "password": str(payload.get("password", ""))[:64],
                "host_name": str(payload.get("host_name", ""))[:128],
                "user_name": str(payload.get("user_name", ""))[:128],
                "note": str(payload.get("note", ""))[:256],
                "gateway_host": str(payload.get("gateway_host", ""))[:256],
                "gateway_port": int(payload.get("gateway_port", 9099) or 9099),
                "self_hosted": bool(payload.get("self_hosted", False)),
                "platform": str(payload.get("platform", ""))[:32],
                "version": str(payload.get("version", ""))[:64],
                "require_approval": bool(payload.get("require_approval", True)),
                "first_seen": first_seen,
                "last_seen": now,
            }
            self._entries[device_id] = record
            return dict(record)

    def remove(self, device_id: str) -> bool:
        key = device_id.strip()
        with self._lock:
            return self._entries.pop(key, None) is not None

    def list_queue(self) -> list[dict[str, Any]]:
        now = time.time()
        with self._lock:
            self._prune_locked(now)
            ordered = sorted(
                self._entries.values(),
                key=lambda item: item["last_seen"],
                reverse=True,
            )
            return [
                {
                    "device_id": item["device_id"],
                    "password": item["password"],
                    "host_name": item["host_name"],
                    "user_name": item["user_name"],
                    "note": item["note"],
                    "gateway_host": item["gateway_host"],
                    "gateway_port": item["gateway_port"],
                    "self_hosted": item["self_hosted"],
                    "platform": item["platform"],
                    "version": item["version"],
                    "require_approval": item["require_approval"],
                    "waiting_seconds": max(0, int(now - item["first_seen"])),
                }
                for item in ordered
            ]

    def count(self) -> int:
        now = time.time()
        with self._lock:
            self._prune_locked(now)
            return len(self._entries)


def make_handler(store: SupportQueueStore, auth_token: str):
    class SupportHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt: str, *args: Any) -> None:
            sys.stderr.write(f"[support-callhome] {self.address_string()} - {fmt % args}\n")

        def _send_json(self, status: int, body: dict[str, Any]) -> None:
            raw = json.dumps(body).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(raw)

        def _authorized(self) -> bool:
            if not auth_token:
                return True
            header = self.headers.get("Authorization", "")
            expected = f"Bearer {auth_token}"
            return hmac.compare_digest(header, expected)

        def _read_json(self) -> dict[str, Any] | None:
            try:
                length = int(self.headers.get("Content-Length", "0"))
            except ValueError:
                return None
            if length <= 0 or length > 65536:
                return None
            raw = self.rfile.read(length)
            try:
                parsed = json.loads(raw.decode("utf-8"))
            except (UnicodeDecodeError, json.JSONDecodeError):
                return None
            return parsed if isinstance(parsed, dict) else None

        def do_GET(self) -> None:
            path = urlparse(self.path).path.rstrip("/") or "/"
            if path == "/healthz":
                self._send_json(HTTPStatus.OK, {"ok": True, "waiting": store.count()})
                return
            if path == "/api/v1/support/queue":
                if not self._authorized():
                    self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "unauthorized"})
                    return
                self._send_json(HTTPStatus.OK, {"requests": store.list_queue()})
                return
            self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})

        def do_POST(self) -> None:
            path = urlparse(self.path).path.rstrip("/")
            if path != "/api/v1/support/checkin":
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})
                return
            if not self._authorized():
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "unauthorized"})
                return
            payload = self._read_json()
            if payload is None:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_json"})
                return
            try:
                entry = store.upsert(payload)
            except ValueError as exc:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": str(exc)})
                return
            self._send_json(HTTPStatus.OK, {"ok": True, "device_id": entry["device_id"]})

        def do_DELETE(self) -> None:
            path = urlparse(self.path).path.rstrip("/")
            prefix = "/api/v1/support/checkin/"
            if not path.startswith(prefix):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})
                return
            if not self._authorized():
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "unauthorized"})
                return
            device_id = path[len(prefix) :]
            removed = store.remove(device_id)
            self._send_json(HTTPStatus.OK, {"ok": True, "removed": removed})

    return SupportHandler


def main() -> int:
    host = os.environ.get("SUPPORT_HOST", "0.0.0.0")
    port = int(os.environ.get("SUPPORT_PORT", "9100"))
    token = os.environ.get("SUPPORT_TOKEN", "").strip()
    ttl = int(os.environ.get("SUPPORT_TTL_SECONDS", "35"))

    store = SupportQueueStore(ttl_seconds=ttl)
    server = ThreadingHTTPServer((host, port), make_handler(store, token))

    def shutdown_handler(_signum: int, _frame: Any) -> None:
        threading.Thread(target=server.shutdown, daemon=True).start()

    signal.signal(signal.SIGINT, shutdown_handler)
    signal.signal(signal.SIGTERM, shutdown_handler)

    sys.stderr.write(
        f"[support-callhome] listening on http://{host}:{port} "
        f"(ttl={ttl}s, auth={'enabled' if token else 'disabled'})\n"
    )
    try:
        server.serve_forever()
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
