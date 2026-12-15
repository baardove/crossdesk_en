#!/usr/bin/env python3
"""Lightweight Call-Home queue server for CrossDesk Quick-Support hosts."""

from __future__ import annotations

import hmac
import ipaddress
import json
import os
import re
import secrets
import signal
import sys
import threading
import time
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any
from urllib.parse import unquote, urlparse

from support_ai import AIError, GeminiProvider, SupportAI
from support_triage import classify_issue


API_PREFIX = '/api/v1/support/'
TICKET_TTL_SECONDS = 60
MAX_LAUNCH_TICKETS = 256
QUEUE_TYPES = ("general", "software", "hardware", "network")
PANEL = Path(__file__).with_name('panel.html')


class SupportQueueStore:
    def __init__(self, ttl_seconds: int = 35, gateway: tuple[str, int] | None = None) -> None:
        self._ttl_seconds = max(1, ttl_seconds)
        self._gateway = gateway
        self._lock = threading.Lock()
        self._entries: dict[str, dict[str, Any]] = {}
        self._tickets: dict[str, tuple[float, str, str]] = {}

    def _prune_locked(self, now: float) -> None:
        expired = [
            key
            for key, entry in self._entries.items()
            if now - entry["last_seen"] >= self._ttl_seconds
        ]
        for key in expired:
            del self._entries[key]
        expired_tickets = [
            ticket for ticket, (expires, device_id, request_ref) in self._tickets.items()
            if now >= expires or self._active_launch(device_id, request_ref) is None
        ]
        for ticket in expired_tickets:
            del self._tickets[ticket]

    def upsert(self, payload: dict[str, Any], request_id: str) -> dict[str, Any]:
        device_id = str(payload.get("device_id", "")).strip()
        password = payload.get("password")
        recommended = payload.get("queue_type")
        note = payload.get("note", "")
        if "queue_type" in payload:
            if recommended not in (*QUEUE_TYPES, "auto"):
                raise ValueError("invalid_queue_type")
            if not isinstance(note, str) or len(note) > 256 or (recommended == "auto" and not note.strip()):
                raise ValueError("invalid_note")
        else:
            note = str(note)[:256]
        if not re.fullmatch(r"[0-9]{9}", device_id):
            raise ValueError("invalid_device_id")
        if not isinstance(password, str) or not re.fullmatch(r"[A-Za-z0-9]{6}", password):
            raise ValueError("invalid_password")
        gateway_host, gateway_port = self._gateway or (
            str(payload.get("gateway_host", ""))[:256],
            int(payload.get("gateway_port", 9099) or 9099),
        )
        if not 1 <= gateway_port <= 65535:
            raise ValueError("invalid_gateway_port")

        with self._lock:
            now = time.monotonic()
            self._prune_locked(now)
            existing = self._entries.get(device_id)
            if existing and not hmac.compare_digest(existing["request_id"], request_id):
                raise PermissionError("checkin_conflict")
            if existing is None and len(self._entries) >= 256:
                raise OverflowError("queue_full")
            reassigned = existing is not None and existing["reassigned"]
            if reassigned:
                queue_type = existing["queue_type"]
            elif recommended is None:
                queue_type = "general"
            elif existing and existing["recommendation"] == recommended and existing["note"] == note:
                queue_type = existing["queue_type"]
            else:
                queue_type = classify_issue(note, recommended)
            same_queue = existing is not None and existing["queue_type"] == queue_type
            first_seen = existing["first_seen"] if same_queue else now
            if same_queue and existing["password"] == password:
                request_ref = existing["request_ref"]
            else:
                request_ref = secrets.token_hex(32)
            record = {
                "device_id": device_id,
                "request_id": request_id,
                "request_ref": request_ref,
                "password": password,
                "queue_type": queue_type,
                "recommendation": recommended,
                "reassigned": reassigned,
                "host_name": str(payload.get("host_name", ""))[:128],
                "user_name": str(payload.get("user_name", ""))[:128],
                "note": note,
                "gateway_host": gateway_host,
                "gateway_port": gateway_port,
                "self_hosted": self._gateway is not None or bool(payload.get("self_hosted", False)),
                "platform": str(payload.get("platform", ""))[:32],
                "version": str(payload.get("version", ""))[:64],
                "require_approval": True,
                "first_seen": first_seen,
                "last_seen": now,
            }
            self._entries[device_id] = record
            queued = self._ordered_entries_locked((queue_type,))
            return dict(record, queue_position=queued.index(record) + 1)

    def _ordered_entries_locked(self, queue_types: tuple[str, ...]) -> list[dict[str, Any]]:
        return sorted(
            (item for item in self._entries.values() if item["queue_type"] in queue_types),
            key=lambda item: item["first_seen"],
        )

    def remove(self, device_id: str, request_id: str) -> bool:
        with self._lock:
            self._prune_locked(time.monotonic())
            entry = self._entries.get(device_id)
            if entry is None or not hmac.compare_digest(entry["request_id"], request_id):
                return False
            del self._entries[device_id]
            return True

    @staticmethod
    def _queue_entry(item: dict[str, Any], now: float) -> dict[str, Any]:
        return {
            "device_id": item["device_id"],
            "password": item["password"],
            "queue_type": item["queue_type"],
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

    def list_queue(self, *, panel: bool = False, queue_types: tuple[str, ...] = QUEUE_TYPES) -> list[dict[str, Any]]:
        with self._lock:
            now = time.monotonic()
            self._prune_locked(now)
            requests = []
            for item in self._ordered_entries_locked(queue_types):
                entry = self._queue_entry(item, now)
                if panel:
                    del entry["password"]
                    entry["request_ref"] = item["request_ref"]
                    if item["recommendation"] in QUEUE_TYPES:
                        entry["recommended_queue"] = item["recommendation"]
                    entry["launch_available"] = self._launch_allowed(item)
                requests.append(entry)
            return requests

    def _launch_allowed(self, entry: dict[str, Any]) -> bool:
        return (self._gateway is not None
                and (entry["gateway_host"], entry["gateway_port"]) == self._gateway
                and entry["self_hosted"] is True
                and entry["require_approval"] is True)

    def _active_launch(self, device_id: str, request_ref: str) -> dict[str, Any] | None:
        entry = self._entries.get(device_id)
        if entry and entry["request_ref"] == request_ref and self._launch_allowed(entry):
            return entry
        return None

    def launch(self, device_id: str, request_ref: str, queue_types: tuple[str, ...] = QUEUE_TYPES) -> str | None:
        with self._lock:
            now = time.monotonic()
            self._prune_locked(now)
            entry = self._active_launch(device_id, request_ref)
            if entry is None or entry["queue_type"] not in queue_types:
                return None
            if len(self._tickets) >= MAX_LAUNCH_TICKETS:
                raise OverflowError("launch_busy")
            ticket = secrets.token_hex(32)
            while ticket in self._tickets:
                ticket = secrets.token_hex(32)
            self._tickets[ticket] = (now + TICKET_TTL_SECONDS, device_id, request_ref)
            return ticket

    def reassign(self, device_id: str, request_ref: str, queue_type: str,
                 queue_types: tuple[str, ...]) -> bool:
        with self._lock:
            self._prune_locked(time.monotonic())
            entry = self._entries.get(device_id)
            if (entry is None or entry["request_ref"] != request_ref
                    or entry["queue_type"] not in queue_types):
                return False
            if entry["queue_type"] != queue_type:
                entry["queue_type"] = queue_type
                entry["request_ref"] = secrets.token_hex(32)
            entry["reassigned"] = True
            return True

    def redeem(self, ticket: str) -> dict[str, Any] | None:
        with self._lock:
            now = time.monotonic()
            self._prune_locked(now)
            issued = self._tickets.pop(ticket, None)
            if issued is None:
                return None
            _, device_id, request_ref = issued
            entry = self._active_launch(device_id, request_ref)
            if entry is None:
                return None
            return self._queue_entry(entry, now)

    def count(self) -> int:
        now = time.monotonic()
        with self._lock:
            self._prune_locked(now)
            return len(self._entries)


def make_handler(store: SupportQueueStore, client_token: str, tech_token: str,
                 ai: SupportAI | None = None, *, queue_tokens: dict[str, str] | None = None):
    if queue_tokens is None:
        queue_tokens = {}
    if not isinstance(queue_tokens, dict) or any(
        queue not in QUEUE_TYPES or not isinstance(token, str) or
        not re.fullmatch(r"[!-~]+", token)
        for queue, token in queue_tokens.items()
    ):
        raise ValueError("Invalid queue technician token configuration")
    configured_tokens = [token for token in (client_token, tech_token, *queue_tokens.values()) if token]
    if len(set(configured_tokens)) != len(configured_tokens):
        raise ValueError("Configure distinct client and technician tokens")
    queue_authorizations = [
        (f"Bearer {token}".encode(), (queue,)) for queue, token in queue_tokens.items()
    ]
    if tech_token:
        queue_authorizations.append((f"Bearer {tech_token}".encode(), QUEUE_TYPES))
    ai = ai or SupportAI()
    ai_routes = {
        'ai/chat': ai.chat,
        'ai/live/start': lambda _payload: ai.start(),
        'ai/live/exchange': ai.exchange,
        'ai/live/stop': ai.stop,
    }
    class SupportHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt: str, *args: Any) -> None:
            # HTTP request lines and headers can contain credentials.
            pass

        def setup(self) -> None:
            self.request.settimeout(20)
            super().setup()

        def _send_body(self, status: int, raw: bytes, content_type: str) -> None:
            self.close_connection = True
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(raw)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("X-Frame-Options", "DENY")
            self.end_headers()
            self.wfile.write(raw)

        def _send_json(self, status: int, body: dict[str, Any]) -> None:
            self._send_body(status, json.dumps(body).encode("utf-8"), "application/json")

        def _authorize(self, token: str) -> bool:
            header = self.headers.get("Authorization", "")
            if token and hmac.compare_digest(header.encode(), f"Bearer {token}".encode()):
                return True
            self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "unauthorized"})
            return False

        def _authorize_queues(self) -> tuple[str, ...]:
            authorization = self.headers.get("Authorization", "").encode()
            allowed = ()
            for expected, scope in queue_authorizations:
                if hmac.compare_digest(authorization, expected):
                    allowed = scope
            if not allowed:
                self._send_json(HTTPStatus.UNAUTHORIZED, {"error": "unauthorized"})
            return allowed

        def _request_id(self) -> str:
            request_id = self.headers.get("X-Support-Request-ID", "")
            if not re.fullmatch(r"[0-9a-f]{64}", request_id):
                raise ValueError("invalid_request_id")
            return request_id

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
                self._send_json(HTTPStatus.OK, {"ok": True})
                return
            if path == "/" and PANEL.is_file():
                self._send_body(HTTPStatus.OK, PANEL.read_bytes(), "text/html; charset=utf-8")
                return
            if path == API_PREFIX + "ai/status":
                if self._authorize(client_token):
                    self._send_json(HTTPStatus.OK, {"enabled": ai.enabled})
                return
            if path in (API_PREFIX + "queue", API_PREFIX + "panel"):
                allowed = self._authorize_queues()
                if not allowed:
                    return
                requests = store.list_queue(panel=path.endswith("/panel"), queue_types=allowed)
                self._send_json(HTTPStatus.OK, {"requests": requests, "queue_types": allowed})
                return
            self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})

        def do_POST(self) -> None:
            path = urlparse(self.path).path.rstrip("/")
            route = path.removeprefix(API_PREFIX)
            if path in (API_PREFIX + "launch", API_PREFIX + "redeem", API_PREFIX + "reassign"):
                self._handle_queue_post(route)
                return
            if not path.startswith(API_PREFIX) or (route != "checkin" and route not in ai_routes):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})
                return
            if not self._authorize(client_token):
                return
            payload = self._read_json()
            if payload is None:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_json"})
                return
            try:
                if route == "checkin":
                    entry = store.upsert(payload, self._request_id())
                    result = {
                        "ok": True,
                        "device_id": entry["device_id"],
                        "queue_type": entry["queue_type"],
                        "queue_position": entry["queue_position"],
                    }
                else:
                    result = ai_routes[route](payload)
            except AIError as exc:
                self._send_json(exc.status, {"error": exc.code})
                return
            except PermissionError:
                self._send_json(HTTPStatus.CONFLICT, {"error": "checkin_conflict"})
                return
            except OverflowError:
                self._send_json(HTTPStatus.TOO_MANY_REQUESTS, {"error": "queue_full"})
                return
            except (ValueError, TypeError):
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_request"})
                return
            self._send_json(HTTPStatus.OK, result)

        def _handle_queue_post(self, route: str) -> None:
            if route != "redeem":
                allowed = self._authorize_queues()
                if not allowed:
                    return
            if self.headers.get_content_type() != "application/json":
                self._send_json(HTTPStatus.UNSUPPORTED_MEDIA_TYPE, {"error": "invalid_content_type"})
                return
            payload = self._read_json()
            if payload is None:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_json"})
                return
            if route != "redeem":
                device_id = payload.get("device_id")
                request_ref = payload.get("request_ref")
                if (not isinstance(device_id, str) or not re.fullmatch(r"[0-9]{9}", device_id)
                        or not isinstance(request_ref, str) or not re.fullmatch(r"[0-9a-f]{64}", request_ref)):
                    self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_request"})
                    return
                if route == "reassign":
                    queue_type = payload.get("queue_type")
                    if queue_type not in QUEUE_TYPES:
                        self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_request"})
                    elif not store.reassign(device_id, request_ref, queue_type, allowed):
                        self._send_json(HTTPStatus.NOT_FOUND, {"error": "request_unavailable"})
                    else:
                        self._send_json(HTTPStatus.OK, {"ok": True, "queue_type": queue_type})
                    return
                try:
                    ticket = store.launch(device_id, request_ref, allowed)
                except OverflowError:
                    self._send_json(HTTPStatus.TOO_MANY_REQUESTS, {"error": "launch_busy"})
                    return
                if ticket is None:
                    self._send_json(HTTPStatus.NOT_FOUND, {"error": "request_unavailable"})
                    return
                self._send_json(HTTPStatus.OK, {"ticket": ticket})
                return
            ticket = payload.get("ticket")
            if not isinstance(ticket, str) or not re.fullmatch(r"[0-9a-f]{64}", ticket):
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_request"})
                return
            entry = store.redeem(ticket)
            if entry is None:
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "ticket_unavailable"})
                return
            self._send_json(HTTPStatus.OK, {"requests": [entry]})

        def do_DELETE(self) -> None:
            path = urlparse(self.path).path.rstrip("/")
            prefix = API_PREFIX + "checkin/"
            if not path.startswith(prefix):
                self._send_json(HTTPStatus.NOT_FOUND, {"error": "not_found"})
                return
            if not self._authorize(client_token):
                return
            device_id = unquote(path[len(prefix):])
            try:
                removed = store.remove(device_id, self._request_id())
            except ValueError:
                self._send_json(HTTPStatus.BAD_REQUEST, {"error": "invalid_request_id"})
                return
            self._send_json(HTTPStatus.OK, {"ok": True, "removed": removed})

    return SupportHandler


class SupportHTTPServer(ThreadingHTTPServer):
    def __init__(self, *args):
        self.slots = threading.BoundedSemaphore(32)
        super().__init__(*args)

    def process_request(self, request, client_address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except BaseException:
            self.slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()

    def handle_error(self, request, client_address):
        # Downstream errors may contain authorizations or provider URLs.
        sys.stderr.write("[support-callhome] request failed\n")


def main() -> int:
    host = os.environ.get("SUPPORT_HOST", "127.0.0.1")
    port = int(os.environ.get("SUPPORT_PORT", "9100"))
    client_token = (os.environ.get("SUPPORT_CLIENT_TOKEN") or os.environ.get("SUPPORT_TOKEN", "")).strip()
    tech_token = os.environ.get("SUPPORT_TECH_TOKEN", "").strip()
    ttl = int(os.environ.get("SUPPORT_TTL_SECONDS", "35"))
    key = os.environ.get("GEMINI_API_KEY", "").strip()
    if not client_token or not tech_token or hmac.compare_digest(client_token.encode(), tech_token.encode()):
        sys.stderr.write("[support-callhome] configure a client token and a distinct technician token\n")
        return 1
    if host != "localhost" and not ipaddress.ip_address(host).is_loopback:
        if os.environ.get("SUPPORT_BEHIND_TLS_PROXY") != "1":
            sys.stderr.write("[support-callhome] a non-loopback listener requires a TLS reverse proxy\n")
            return 1

    provider = GeminiProvider(
        key,
        os.environ.get("GEMINI_CHAT_MODEL", "gemini-3.8-flash"),
        os.environ.get("GEMINI_LIVE_MODEL", "gemini-4-live"),
    ) if key else None
    ai = SupportAI(provider)
    gateway_host = os.environ.get("SUPPORT_GATEWAY_HOST", "").strip()
    gateway_port = os.environ.get("SUPPORT_GATEWAY_PORT", "").strip()
    if bool(gateway_host) != bool(gateway_port):
        sys.stderr.write("[support-callhome] configure both gateway host and port\n")
        return 1
    gateway = (gateway_host, int(gateway_port)) if gateway_host else None
    if gateway and (not re.fullmatch(r"[A-Za-z0-9.:-]{1,253}", gateway[0]) or
                    not 1 <= gateway[1] <= 65535):
        sys.stderr.write("[support-callhome] invalid gateway host or port\n")
        return 1
    store = SupportQueueStore(ttl_seconds=ttl, gateway=gateway)
    try:
        queue_tokens = json.loads(os.environ.get("SUPPORT_QUEUE_TOKENS", "{}"))
        if not isinstance(queue_tokens, dict):
            raise ValueError("Invalid queue technician token configuration")
        handler = make_handler(store, client_token, tech_token, ai, queue_tokens=queue_tokens)
    except ValueError:
        sys.stderr.write("[support-callhome] invalid or non-distinct queue technician tokens\n")
        return 1
    server = SupportHTTPServer((host, port), handler)
    finished = threading.Event()

    def reap_expired():
        while not finished.wait(2):
            ai.reap()

    reaper = threading.Thread(target=reap_expired, daemon=True)
    reaper.start()

    def shutdown_handler(_signum: int, _frame: Any) -> None:
        threading.Thread(target=server.shutdown, daemon=True).start()

    signal.signal(signal.SIGINT, shutdown_handler)
    signal.signal(signal.SIGTERM, shutdown_handler)

    sys.stderr.write(
        f"[support-callhome] listening on http://{host}:{port} "
        f"(ttl={ttl}s)\n"
    )
    try:
        server.serve_forever()
    finally:
        server.server_close()
        finished.set()
        reaper.join()
        ai.reap(all_sessions=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
