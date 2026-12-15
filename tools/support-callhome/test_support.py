import io
import json
import threading
import time
import unittest
from collections import deque
from concurrent.futures import ThreadPoolExecutor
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
        handler = make_handler(self.store, "write-only", "technician", self.ai,
                               queue_tokens={"software": "software-tech", "network": "network-tech"})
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

    def test_launch_auth_redemption_and_replacement(self):
        root = "/api/v1/support"
        device_id = "123456789"
        payload = {"device_id": device_id, "password": "Q5Ab63"}
        owner = "a" * 64
        self.store.upsert(payload, owner)
        entry = self.store.list_queue(panel=True)[0]
        self.assertTrue(entry["launch_available"])
        self.assertNotEqual(owner, entry["request_ref"])
        self.store.upsert(payload, owner)
        self.assertEqual(entry["request_ref"], self.store.list_queue(panel=True)[0]["request_ref"])
        launch_data = {"device_id": device_id, "request_ref": entry["request_ref"]}
        for token in (None, "write-only"):
            self.assertEqual(401, self.request("POST", root + "/launch", token=token,
                                               payload=launch_data)[0])
        def launch(data):
            return self.request("POST", root + "/launch", token="technician", payload=data)

        def redeem(ticket):
            return self.request("POST", root + "/redeem", payload={"ticket": ticket})

        self.assertEqual(404, launch(dict(launch_data, request_ref=owner))[0])
        self.assertEqual(400, redeem("garbage")[0])
        status, body = launch(launch_data)
        self.assertEqual(200, status)
        self.assertEqual({"ticket"}, set(body))
        self.assertRegex(body["ticket"], r"^[0-9a-f]{64}$")
        status, result = redeem(body["ticket"])
        self.assertEqual(200, status)
        self.assertEqual(self.store.list_queue(), result["requests"])
        self.assertEqual("Q5Ab63", result["requests"][0]["password"])
        self.assertTrue(result["requests"][0]["require_approval"])
        self.assertEqual(404, redeem(body["ticket"])[0])

        removed = launch(launch_data)[1]["ticket"]
        replaced = launch(launch_data)[1]["ticket"]
        self.assertTrue(self.store.remove(device_id, owner))
        self.assertEqual(404, redeem(removed)[0])
        self.store.upsert(payload, owner)
        self.assertEqual(404, launch(launch_data)[0])
        self.assertEqual(404, redeem(replaced)[0])

    def test_launch_capacity_and_concurrent_redemption(self):
        record = self.store.upsert({"device_id": "123456789", "password": "Q5Ab63"}, "a" * 64)
        route = "/api/v1/support/launch"
        data = {key: record[key] for key in ("device_id", "request_ref")}
        with patch("server.MAX_LAUNCH_TICKETS", 1):
            status, body = self.request("POST", route, token="technician", payload=data)
            self.assertEqual(200, status)
            self.assertEqual(429, self.request("POST", route, token="technician", payload=data)[0])

            def redeem(_):
                return self.request("POST", "/api/v1/support/redeem", payload=body)[0]

            with ThreadPoolExecutor(max_workers=2) as pool:
                self.assertEqual([200, 404], sorted(pool.map(redeem, range(2))))
            self.assertEqual(200, self.request("POST", route, token="technician", payload=data)[0])

    def test_password_change_invalidates_launch(self):
        payload = {"device_id": "123456789", "password": "Q5Ab63"}
        owner = "a" * 64
        entry = self.store.upsert(payload, owner)
        ticket = self.store.launch(entry["device_id"], entry["request_ref"])
        updated = self.store.upsert(dict(payload, password="A5Ab63"), owner)
        self.assertNotEqual(entry["request_ref"], updated["request_ref"])
        self.assertIsNone(self.store.redeem(ticket))

    def test_launch_requires_pinned_gateway(self):
        store = SupportQueueStore()
        record = store.upsert({"device_id": "123456789", "password": "Q5Ab63",
                               "gateway_host": "support.example.test", "self_hosted": True}, "a" * 64)
        self.assertFalse(store.list_queue(panel=True)[0]["launch_available"])
        self.assertIsNone(store.launch(record["device_id"], record["request_ref"]))

    def test_launch_expires_with_queue_or_ticket(self):
        store = SupportQueueStore(ttl_seconds=90, gateway=("support.example.test", 9099))
        with patch("server.time.monotonic", return_value=10):
            entry = store.upsert({"device_id": "123456789", "password": "Q5Ab63"}, "a" * 64)
            ticket = store.launch(entry["device_id"], entry["request_ref"])
        with patch("server.time.monotonic", return_value=70):
            self.assertIsNone(store.redeem(ticket))
            self.assertEqual(1, store.count())
            ticket = store.launch(entry["device_id"], entry["request_ref"])
        with patch("server.time.monotonic", return_value=100):
            self.assertIsNone(store.redeem(ticket))
            self.assertIsNone(store.launch(entry["device_id"], entry["request_ref"]))

    def test_specialist_visibility_and_reassignment(self):
        root = "/api/v1/support"
        legacy = {"device_id": "123456789", "password": "Q5Ab63", "note": "VPN drops on Wi-Fi"}
        triage = dict(legacy, device_id="123456780", queue_type="software")

        def checkin(value, owner):
            return self.request("POST", root + "/checkin", token="write-only", owner=owner, payload=value)

        self.assertEqual("general", checkin(legacy, "a" * 64)[1]["queue_type"])
        self.assertEqual("network", checkin(triage, "b" * 64)[1]["queue_type"])
        self.assertEqual(400, checkin(dict(triage, queue_type="auto", note=" "), "b" * 64)[0])
        self.assertEqual(400, checkin(dict(triage, queue_type="other"), "b" * 64)[0])
        self.assertEqual(400, checkin(dict(triage, note="x" * 257), "b" * 64)[0])

        def get(path, token):
            status, data = self.request("GET", root + path, token=token)
            self.assertEqual(200, status)
            return data

        all_queue = get("/queue", "technician")
        self.assertEqual(["general", "software", "hardware", "network"], all_queue["queue_types"])
        self.assertEqual(["general", "network"], [entry["queue_type"] for entry in all_queue["requests"]])
        self.assertEqual({"requests": [], "queue_types": ["software"]}, get("/queue", "software-tech"))
        active = get("/panel", "network-tech")
        self.assertEqual(["network"], active["queue_types"])
        self.assertEqual(1, len(active["requests"]))
        entry = active["requests"][0]
        self.assertEqual("software", entry["recommended_queue"])
        self.assertNotIn("password", entry)
        selection = {key: entry[key] for key in ("device_id", "request_ref")}

        def post(route, token, payload):
            return self.request("POST", root + route, token=token, payload=payload)

        self.assertEqual(404, post("/launch", "software-tech", selection)[0])
        status, ticket = post("/launch", "network-tech", selection)
        self.assertEqual(200, status)
        move = dict(selection, queue_type="software")
        for token in (None, "write-only"):
            self.assertEqual(401, post("/reassign", token, move)[0])
        self.assertEqual(404, post("/reassign", "software-tech", move)[0])
        self.assertEqual(400, post("/reassign", "network-tech", dict(move, queue_type="auto"))[0])
        self.assertEqual((200, {"ok": True, "queue_type": "software"}),
                         post("/reassign", "network-tech", move))
        self.assertEqual(404, post("/redeem", None, ticket)[0])
        self.assertEqual(404, post("/reassign", "technician", move)[0])
        self.assertEqual([], get("/panel", "network-tech")["requests"])
        moved = get("/panel", "software-tech")["requests"][0]
        self.assertNotEqual(entry["request_ref"], moved["request_ref"])
        self.assertEqual("software", checkin(triage, "b" * 64)[1]["queue_type"])
        self.assertEqual("software", checkin(dict(legacy, device_id=entry["device_id"]), "b" * 64)[1]["queue_type"])
        self.assertEqual(moved["request_ref"], get("/panel", "software-tech")["requests"][0]["request_ref"])

    def test_recommendation_changes_fork_queue_wait_and_invalidate_ticket(self):
        payload = {"device_id": "123456789", "password": "Q5Ab63", "queue_type": "network"}
        owner = "a" * 64
        with patch("server.time.monotonic", return_value=10):
            entry = self.store.upsert(payload, owner)
            ticket = self.store.launch(entry["device_id"], entry["request_ref"])
        with patch("server.time.monotonic", return_value=20):
            self.assertEqual(10, self.store.list_queue()[0]["waiting_seconds"])
            moved = self.store.upsert(dict(payload, queue_type="hardware"), owner)
            self.assertNotEqual(entry["request_ref"], moved["request_ref"])
            self.assertEqual(0, self.store.list_queue()[0]["waiting_seconds"])
            self.assertIsNone(self.store.redeem(ticket))
            self.assertTrue(self.store.reassign(moved["device_id"], moved["request_ref"],
                                                "software", ("hardware",)))
        with patch("server.time.monotonic", return_value=30):
            self.assertEqual(10, self.store.list_queue()[0]["waiting_seconds"])

    def test_specialist_tokens_must_be_distinct_and_valid(self):
        for tokens in (
            {"auto": "third"}, {"hardware": "write-only"}, {"software": "technician"},
            {"software": "third", "hardware": "third"}, {"software": ""},
            {"software": ["third"]},
        ):
            with self.subTest(tokens=tokens):
                with self.assertRaises(ValueError):
                    make_handler(self.store, "write-only", "technician", queue_tokens=tokens)

    def test_checkin_position_matches_assigned_panel_queue(self):
        root = "/api/v1/support"

        def checkin(device_id, queue_type, owner):
            status, response = self.request(
                "POST", root + "/checkin", token="write-only", owner=owner * 64,
                payload={"device_id": device_id, "password": "Q5Ab63", "queue_type": queue_type},
            )
            self.assertEqual(200, status)
            return response

        def network_panel():
            status, response = self.request("GET", root + "/panel", token="network-tech")
            self.assertEqual(200, status)
            return response["requests"]

        first, second, third = "123456789", "123456788", "123456787"
        with patch("server.time.monotonic", return_value=10):
            self.assertEqual(1, checkin(first, "network", "a")["queue_position"])
        with patch("server.time.monotonic", return_value=20):
            self.assertEqual(2, checkin(second, "network", "b")["queue_position"])
            self.assertEqual(1, checkin(third, "software", "c")["queue_position"])
            software_request = self.store.list_queue(panel=True, queue_types=("software",))[0]
            self.assertTrue(self.store.reassign(third, software_request["request_ref"],
                                                "network", ("software",)))
        with patch("server.time.monotonic", return_value=30):
            self.assertEqual({
                "ok": True, "device_id": third, "queue_type": "network", "queue_position": 3,
            }, checkin(third, "software", "c"))
            self.assertEqual([first, second, third], [item["device_id"] for item in network_panel()])
            self.assertEqual(2, checkin(second, "network", "b")["queue_position"])
        with patch("server.time.monotonic", return_value=46):
            self.assertEqual(2, checkin(third, "software", "c")["queue_position"])
            self.assertEqual([second, third], [item["device_id"] for item in network_panel()])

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
