"""Gemini transports for the authenticated CrossDesk support endpoints."""

from __future__ import annotations

import base64
import json
import logging
import re
import secrets
import threading
import time
from contextlib import suppress
from dataclasses import dataclass, field
from http import HTTPStatus
from urllib.parse import urlencode
from urllib.request import HTTPRedirectHandler, Request, build_opener

SYSTEM_INSTRUCTION = (
    "Provide concise, practical remote desktop and CrossDesk support. "
    "Never ask for credentials, access passwords, API keys, or authentication codes. "
    "If asked to diagnose a problem, explain the steps the user can take."
)
LIVE_URL = (
    "wss://generativelanguage.googleapis.com/ws/"
    "google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
)
# The handshake URI carries the server-side key. Keep websocket wire logging
# isolated even when the embedding process enables verbose root logging.
LIVE_LOGGER = logging.Logger("crossdesk.support.gemini_live", logging.CRITICAL + 1)
MAX_CHAT_TURN = 4096
MAX_INPUT_AUDIO = 12800  # 400 ms of 16 kHz signed PCM16 mono.
MAX_OUTPUT_AUDIO = 19200  # 400 ms of 24 kHz signed PCM16 mono.


class AIError(Exception):
    def __init__(self, status: HTTPStatus, code: str):
        self.status = status
        self.code = code


def decode_audio(value: str, limit: int) -> bytes:
    if not isinstance(value, str) or len(value) > ((limit + 2) // 3) * 4:
        raise ValueError("invalid_audio")
    raw = base64.b64decode(value, validate=True)
    if len(raw) > limit or len(raw) % 2:
        raise ValueError("invalid_audio")
    return raw


class NoRedirect(HTTPRedirectHandler):
    """Reject redirects so the Gemini API key stays on the provider origin."""

    def redirect_request(self, *args, **kwargs):
        return None


def close_socket(socket) -> None:
    # A failed upstream close must not prevent local state from being released
    # or put provider diagnostics, which may contain the API key, into logs.
    with suppress(Exception):
        socket.close()


class GeminiProvider:
    def __init__(self, key: str, chat_model: str, live_model: str):
        for model in (chat_model, live_model):
            if not re.fullmatch(r"[a-zA-Z0-9._-]{1,100}", model):
                raise ValueError("Invalid Gemini model name")
        self._key = key
        self._chat_model = chat_model
        self._live_model = live_model

    def chat(self, contents: list[dict]) -> str:
        payload = {
            "systemInstruction": {"parts": [{"text": SYSTEM_INSTRUCTION}]},
            "contents": contents,
            "generationConfig": {"maxOutputTokens": 1024},
        }
        request = Request(
            "https://generativelanguage.googleapis.com/v1beta/models/"
            f"{self._chat_model}:generateContent",
            data=json.dumps(payload).encode(),
            headers={"Content-Type": "application/json", "x-goog-api-key": self._key},
        )
        with build_opener(NoRedirect()).open(request, timeout=12) as response:
            body = response.read(65537)
        if len(body) > 65536:
            raise ValueError("provider_response_too_large")
        parts = json.loads(body)["candidates"][0]["content"]["parts"]
        reply = "".join(part.get("text", "") for part in parts if not part.get("thought"))
        if not reply:
            raise ValueError("empty_provider_response")
        return reply

    def start_live(self):
        from websockets.sync.client import connect

        socket = connect(
            f"{LIVE_URL}?{urlencode({'key': self._key})}",
            open_timeout=8, close_timeout=1, max_size=131072, max_queue=8,
            logger=LIVE_LOGGER,
        )
        try:
            socket.send(json.dumps({
                "setup": {
                    "model": f"models/{self._live_model}",
                    "generationConfig": {"responseModalities": ["AUDIO"]},
                    "systemInstruction": {"parts": [{"text": SYSTEM_INSTRUCTION}]},
                },
            }))
            if "setupComplete" not in json.loads(socket.recv(timeout=8)):
                raise ValueError("provider_setup_failed")
            return socket
        except Exception:
            close_socket(socket)
            raise


@dataclass
class LiveSession:
    socket: object
    started: float
    last_exchange: float
    next_audio: float
    lock: threading.Lock = field(default_factory=threading.Lock)
    pending: bytearray = field(default_factory=bytearray)
    sending_audio: bool = False

    def exchange(self, audio: bytes) -> dict:
        now = time.monotonic()
        if audio and self.next_audio - now > 0.4:
            raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "audio_rate_limit")
        if audio:
            self.next_audio = max(now, self.next_audio) + len(audio) / 32000
            self.socket.send(json.dumps({"realtimeInput": {"audio": {
                "data": base64.b64encode(audio).decode("ascii"),
                "mimeType": "audio/pcm;rate=16000",
            }}}))
            self.sending_audio = True
        elif self.sending_audio:
            self.socket.send(json.dumps({"realtimeInput": {"audioStreamEnd": True}}))
            self.sending_audio = False

        interrupted = False
        for attempt in range(8):
            try:
                message = json.loads(self.socket.recv(timeout=0.03 if attempt == 0 else 0))
            except TimeoutError:
                break
            if "goAway" in message:
                raise ValueError("provider_session_closed")
            content = message.get("serverContent", {})
            if content.get("interrupted"):
                self.pending.clear()
                interrupted = True
            for part in content.get("modelTurn", {}).get("parts", []):
                item = part.get("inlineData", {})
                if item.get("mimeType") == "audio/pcm;rate=24000":
                    self.pending.extend(decode_audio(item["data"], 65536))
                    if len(self.pending) > MAX_OUTPUT_AUDIO * 2:
                        del self.pending[:-MAX_OUTPUT_AUDIO * 2]

        chunk = self.pending[:MAX_OUTPUT_AUDIO]
        del self.pending[:len(chunk)]
        self.last_exchange = time.monotonic()
        return {"audio": base64.b64encode(chunk).decode("ascii"), "interrupted": interrupted}


class SupportAI:
    def __init__(self, provider=None):
        self._provider = provider
        self._sessions: dict[str, LiveSession] = {}
        self._lock = threading.Lock()
        self._starts_in_progress = 0
        self._next_chat = 0.0
        self._next_start = 0.0
        self._chat_slot = threading.BoundedSemaphore(2)

    @property
    def enabled(self) -> bool:
        return self._provider is not None

    def _require_provider(self):
        if not self.enabled:
            raise AIError(HTTPStatus.SERVICE_UNAVAILABLE, "ai_unavailable")

    def _rate_limit(self, attr: str, seconds: float):
        now = time.monotonic()
        if now < getattr(self, attr):
            raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "ai_rate_limit")
        setattr(self, attr, now + seconds)

    def chat(self, payload: dict) -> dict:
        self._require_provider()
        messages = payload.get("messages")
        if not isinstance(messages, list) or not 1 <= len(messages) <= 16:
            raise ValueError("invalid_messages")
        contents = []
        total = 0
        for index, message in enumerate(messages):
            role = "user" if index % 2 == 0 else "assistant"
            if not isinstance(message, dict) or message.get("role") != role:
                raise ValueError("invalid_messages")
            value = message.get("text")
            if not isinstance(value, str) or not value.strip() or len(value) > MAX_CHAT_TURN:
                raise ValueError("invalid_messages")
            total += len(value)
            contents.append({"role": "user" if role == "user" else "model",
                             "parts": [{"text": value}]})
        if len(contents) % 2 == 0 or total > 16000:
            raise ValueError("invalid_messages")
        with self._lock:
            self._rate_limit("_next_chat", 0.5)
        if not self._chat_slot.acquire(blocking=False):
            raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "ai_busy")
        try:
            return {"reply": self._provider.chat(contents)[:MAX_CHAT_TURN]}
        except Exception:
            raise AIError(HTTPStatus.BAD_GATEWAY, "ai_provider_error") from None
        finally:
            self._chat_slot.release()

    def start(self) -> dict:
        self._require_provider()
        with self._lock:
            self._rate_limit("_next_start", 1)
            if len(self._sessions) + self._starts_in_progress >= 4:
                raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "ai_busy")
            self._starts_in_progress += 1
        try:
            socket = self._provider.start_live()
            now = time.monotonic()
            session_id = secrets.token_urlsafe(32)
            with self._lock:
                self._sessions[session_id] = LiveSession(socket, now, now, now)
            return {"session_id": session_id}
        except Exception:
            raise AIError(HTTPStatus.BAD_GATEWAY, "ai_provider_error") from None
        finally:
            with self._lock:
                self._starts_in_progress -= 1

    @staticmethod
    def _session_id(payload: dict) -> str:
        value = payload.get("session_id")
        if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9_-]{43}", value):
            raise ValueError("invalid_session_id")
        return value

    def exchange(self, payload: dict) -> dict:
        session_id = self._session_id(payload)
        audio = decode_audio(payload.get("audio"), MAX_INPUT_AUDIO)
        with self._lock:
            session = self._sessions.get(session_id)
            if not session:
                raise AIError(HTTPStatus.NOT_FOUND, "ai_session_not_found")
            if not session.lock.acquire(blocking=False):
                raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "ai_session_busy")
        try:
            if session.last_exchange != session.started and time.monotonic() - session.last_exchange < 0.035:
                raise AIError(HTTPStatus.TOO_MANY_REQUESTS, "ai_rate_limit")
            return session.exchange(audio)
        except AIError:
            raise
        except Exception:
            with self._lock:
                self._sessions.pop(session_id, None)
            close_socket(session.socket)
            raise AIError(HTTPStatus.BAD_GATEWAY, "ai_provider_error") from None
        finally:
            session.lock.release()

    def stop(self, payload: dict) -> dict:
        session_id = self._session_id(payload)
        with self._lock:
            session = self._sessions.pop(session_id, None)
        if session:
            with session.lock:
                close_socket(session.socket)
        return {"ok": True}

    def reap(self, *, all_sessions=False):
        now = time.monotonic()
        expired = []
        with self._lock:
            for session_id, session in list(self._sessions.items()):
                if all_sessions or now - session.last_exchange > 25 or now - session.started > 900:
                    expired.append(self._sessions.pop(session_id))
        for session in expired:
            with session.lock:
                close_socket(session.socket)
