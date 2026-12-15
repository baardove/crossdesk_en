import io
import json
import threading
import time
import unittest
from collections import deque
from contextlib import redirect_stderr
from http.client import HTTPConnection
from unittest.mock import patch

from server import SupportHTTPServer, SupportQueueStore, make_handler
from support_ai import SupportAI


class FakeSocket:
    def __init__(self):
        self.closed = False
        self.sent = []
        self.incoming = deque()

    def send(self, message):
        self.sent.append(json.loads(message))

    def recv(self, timeout):
        if not self.incoming:
            raise TimeoutError
        return json.dumps(self.incoming.popleft())

    def close(self):
        self.closed = True


class FakeProvider:
    def __init__(self):
        self.chats = []
        self.socket = FakeSocket()

    def chat(self, contents):
        self.chats.append(contents)
        return "Test reply"

    def start_live(self):
        return self.socket


class SupportTest(unittest.TestCase):
    def setUp(self):
        self.provider = FakeProvider()
        self.ai = SupportAI(self.provider)
        self.store = SupportQueueStore(gateway=("support.example.test", 9099))
        handler = make_handler(self.store, "write-only", "technician", self.ai)
        self.server = SupportHTTPServer(("127.0.0.1", 0), handler)
        self.thread = threading.Thread(target=self.server.serve_forever)
        self.thread.start()
        self.addCleanup(self.thread.join)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def request(self, method, path, *, token=None, payload=None, owner=None):
        headers = {}
        if token is not None:
            headers["Authorization"] = f"Bearer {token}"
        if owner is not None:
            headers["X-Support-Request-ID"] = owner
        if payload is not None:
            headers["Content-Type"] = "application/json"
        connection = HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        try:
            body = None if payload is None else json.dumps(payload)
            connection.request(method, path, body, headers)
            response = connection.getresponse()
            raw = response.read()
            if response.getheader("Content-Type") == "application/json":
                raw = json.loads(raw)
            return response.status, raw
        finally:
            connection.close()

    def test_queue_auth_fifo_gateway_and_owner(self):
        root = "/api/v1/support"
        queue = root + "/queue"
        checkin = root + "/checkin"
        panel = root + "/panel"
        for token in (None, "write-only"):
            self.assertEqual(401, self.request("GET", queue, token=token)[0])
            self.assertEqual(401, self.request("GET", panel, token=token)[0])

        payload = {"device_id": "123456789", "password": "Q5Ab63",
                   "gateway_host": "wrong.example.test", "require_approval": False,
                   "gateway_port": 12345, "self_hosted": False}
        for token in (None, "technician"):
            self.assertEqual(401, self.request("POST", checkin, token=token, payload=payload)[0])

        def submit(data, owner):
            return self.request("POST", checkin, token="write-only", payload=data, owner=owner)[0]

        first, second = "a" * 64, "b" * 64
        self.assertEqual(400, submit(payload, None))
        self.assertEqual(400, submit(dict(payload, device_id="invalid"), first))
        self.assertEqual(400, submit(dict(payload, password="incorrect!"), first))
        self.assertEqual(200, submit(payload, first))
        self.assertEqual(409, submit(payload, second))
        self.assertEqual(200, submit(dict(payload, device_id="123456780"), second))
        self.assertEqual(200, submit(payload, first))

        response, data = self.request("GET", queue, token="technician")
        self.assertEqual(200, response)
        self.assertEqual(["123456789", "123456780"], [entry["device_id"] for entry in data["requests"]])
        entry = data["requests"][0]
        self.assertEqual("Q5Ab63", entry["password"])
        self.assertEqual("support.example.test", entry["gateway_host"])
        self.assertEqual(9099, entry["gateway_port"])
        self.assertTrue(entry["self_hosted"])
        self.assertTrue(entry["require_approval"])
        self.assertNotIn("request_id", entry)
        response, data = self.request("GET", panel, token="technician")
        self.assertEqual(200, response)
        self.assertNotIn("password", data["requests"][0])
        self.assertNotIn("request_id", data["requests"][0])

        delete = checkin + "/123456789"
        self.assertEqual((200, {"ok": True, "removed": False}),
                         self.request("DELETE", delete, token="write-only", owner=second))
        self.assertEqual((200, {"ok": True, "removed": True}),
                         self.request("DELETE", delete, token="write-only", owner=first))

    def test_queue_ttl(self):
        with patch("server.time.monotonic", return_value=10):
            self.store.upsert({"device_id": "123456789", "password": "Q5Ab63"}, "a" * 64)
        with patch("server.time.monotonic", return_value=46):
            self.assertEqual([], self.store.list_queue())

    def test_ai_chat_and_live_routes(self):
        root = "/api/v1/support/ai"
        messages = [{"role": "user", "text": "How do I rotate the remote display?"}]
        for token in (None, "technician"):
            self.assertEqual(401, self.request("POST", root + "/chat", token=token,
                                               payload={"messages": messages})[0])

        def post(path, payload):
            return self.request("POST", root + path, token="write-only", payload=payload)

        self.assertEqual((200, {"reply": "Test reply"}),
                         post("/chat", {"messages": messages, "password": "secret"}))
        self.assertEqual([{"role": "user", "parts": [{"text": messages[0]["text"]}]}],
                         self.provider.chats[0])
        self.assertEqual(400, post("/chat", {"messages": [{"role": "system", "text": "x"}]})[0])
        self.assertEqual(429, post("/chat", {"messages": messages})[0])

        response, body = post("/live/start", {})
        self.assertEqual(200, response)
        session_id = body["session_id"]
        exchange = {"session_id": session_id, "audio": "???!"}
        self.assertEqual(400, post("/live/exchange", exchange)[0])
        socket = self.provider.socket
        socket.incoming.append({"serverContent": {"modelTurn": {"parts": [
            {"inlineData": {"mimeType": "audio/pcm;rate=24000", "data": "AAA="}}]}}})
        exchange["audio"] = "AQI="
        self.assertEqual((200, {"audio": "AAA=", "interrupted": False}),
                         post("/live/exchange", exchange))
        self.assertEqual([{"realtimeInput": {"audio": {"mimeType": "audio/pcm;rate=16000",
                                                        "data": "AQI="}}}], socket.sent)
        self.assertEqual(429, post("/live/exchange", exchange)[0])
        time.sleep(0.05)
        socket.incoming.append({"serverContent": {"interrupted": True}})
        self.assertEqual((200, {"audio": "", "interrupted": True}),
                         post("/live/exchange", dict(exchange, audio="")))
        self.assertEqual({"realtimeInput": {"audioStreamEnd": True}}, socket.sent[-1])
        self.assertEqual(200, post("/live/stop", {"session_id": session_id})[0])
        self.assertTrue(socket.closed)
        self.assertEqual(404, post("/live/exchange", exchange)[0])

    def test_ai_status_requires_client_token(self):
        path = "/api/v1/support/ai/status"
        for token in (None, "technician"):
            self.assertEqual(401, self.request("GET", path, token=token)[0])
        self.assertEqual((200, {"enabled": True}),
                         self.request("GET", path, token="write-only"))
        with patch.object(self.ai, "_provider", None):
            self.assertEqual((200, {"enabled": False}),
                             self.request("GET", path, token="write-only"))
        self.assertEqual([], self.provider.chats)

    def test_ai_reply_can_be_reused_and_provider_errors_are_redacted(self):
        path = "/api/v1/support/ai/chat"
        messages = [{"role": "user", "text": "First message"}]
        with patch.object(self.provider, "chat", return_value="x" * 8192):
            response, body = self.request("POST", path, token="write-only", payload={"messages": messages})
        self.assertEqual(200, response)
        self.assertEqual(4096, len(body["reply"]))
        messages.extend([{"role": "assistant", "text": body["reply"]},
                         {"role": "user", "text": "Follow-up"}])
        log = io.StringIO()
        with (patch.object(self.ai, "_next_chat", 0),
              patch.object(self.provider, "chat", side_effect=RuntimeError("secret-provider-key")),
              redirect_stderr(log)):
            self.assertEqual((502, {"error": "ai_provider_error"}),
                             self.request("POST", path, token="write-only", payload={"messages": messages}))
        self.assertNotIn("secret-provider-key", log.getvalue())

    def test_live_session_timeout(self):
        session = self.ai.start()["session_id"]
        with patch("support_ai.time.monotonic", return_value=time.monotonic() + 26):
            self.ai.reap()
        self.assertTrue(self.provider.socket.closed)
        self.assertEqual((404, {"error": "ai_session_not_found"}),
                         self.request("POST", "/api/v1/support/ai/live/exchange",
                                      token="write-only", payload={"session_id": session, "audio": ""}))

    def test_panel_shell(self):
        response, html = self.request("GET", "/")
        self.assertEqual(200, response)
        self.assertIn(b"./api/v1/support/panel", html)
        self.assertNotIn(b"localStorage", html)
