# CrossDesk Support Call-Home Server

Run a private support queue for CrossDesk Support hosts. Technicians can use the web panel or open **Queue** beside **DeskHub** in the full desktop app. Requests appear oldest first and expire after 35 seconds unless the host checks in again.

## Run the service

Provide distinct, randomly generated values for `SUPPORT_CLIENT_TOKEN` and `SUPPORT_TECH_TOKEN` through the server environment. Share the client token with the support clients. Keep the technician token in the full desktop app and with authorized operators. Existing deployments may use `SUPPORT_TOKEN` as the client token.

Run `python3 tools/support-callhome/server.py` for a loopback-only listener at `127.0.0.1:9100`. Use `SUPPORT_PORT` or `SUPPORT_TTL_SECONDS` to change the port or the request expiry. Set both `SUPPORT_GATEWAY_HOST` and `SUPPORT_GATEWAY_PORT` to restrict queue connections to your self-hosted CrossDesk gateway.

For Docker Compose, create a private `.env` alongside `compose.yaml` and run
`docker compose up -d --build` from this directory. The Compose service publishes
only on `127.0.0.1:19100`. Include `nginx-support.conf` inside the Nginx HTTPS
server block to serve the queue at `/support/`.

To run the container directly, place the environment values in a private file outside the repository and put the loopback-published port behind a TLS reverse proxy.

```sh
docker build -t crossdesk-support-callhome tools/support-callhome
docker run -d --name crossdesk-support-callhome \
  --env-file /path/to/private/support.env \
  -e SUPPORT_HOST=0.0.0.0 -e SUPPORT_BEHIND_TLS_PROXY=1 \
  -p 127.0.0.1:19100:9100 crossdesk-support-callhome
```

If the public URL uses a subpath such as `https://support.example.com/support/`, configure the proxy to strip `/support` before forwarding and redirect `/support` to `/support/`. Use that same base path in the full desktop app and the host configuration.

## Specialist queues

The host suggests a queue or supplies a description, or does both. The server chooses the queue. The four queue IDs are `general`, `software`, `hardware` and `network`. Send `queue_type` with the suggestion or `auto` for a description alone. Use a nonblank `note` for automatic routing, with a limit of 256 characters. Older clients that omit the type enter General.

A small Naive Bayes classifier uses built-in English and Norwegian examples on the support server. The suggestion influences the score and provides a fallback when evidence is weak. Without a clear match or suggestion, requests go to General. Routing works independently of Gemini. An agent can select a destination in the web panel and choose **Move**. The change persists across refreshes of that request, preserves its arrival time and invalidates earlier links. The host sees the change on the next check-in. Queue entries, assignments and links live in memory and reset on service restart.

The main technician token sees all teams. For limited access, set `SUPPORT_QUEUE_TOKENS` to a JSON object mapping queue IDs to distinct, high-entropy bearer tokens. Give each specialist only their own token. The server checks the current team on every list, launch and transfer. A technician can transfer a request out of their queue. They immediately lose access to it unless they also have access to the destination.

## Open the full Mac app

Set both gateway environment variables and use the standard macOS installer. The receive-only app does not register the URL scheme. The web panel sends a single-use ticket via `crossdesk-support://connect/<ticket>`. A ticket expires after 60 seconds, is bound to one active request and carries no password or technician credential. Treat the link as private. The desktop app redeems it over HTTPS using the configured Call-Home base URL. Only the selected device is returned, and the host still approves access.

The default deployment uses `https://crossdesk.45webs.com/support` and pins its gateway to `crossdesk.45webs.com` on port 9099. For another server, configure its HTTPS URL and technician token in Settings. When both settings are empty, the Mac Queue tab can use an owner-only 0600 file at `~/.config/crossdesk-support/technician-token.txt` containing a 64-character hexadecimal token for the default deployment. Credentials stay outside the full app bundle.

## Endpoints

| Method and path | Authorization | Result |
| --- | --- | --- |
| `GET /healthz` | Public | Service health |
| `GET /` | Public | Technician sign-in page |
| `GET /api/v1/support/panel` | Technician bearer token | Queue without passwords |
| `GET /api/v1/support/queue` | Technician bearer token | Legacy queue with temporary access passwords |
| `POST /api/v1/support/launch` | Technician with access to this queue | Exchange device ID and current request reference for a one-use ticket |
| `POST /api/v1/support/redeem` | One-use ticket in JSON body | Consume the ticket and return one connection target |
| `POST /api/v1/support/reassign` | Technician with access to this queue | Move the referenced device request to a destination queue |
| `POST /api/v1/support/checkin` | Client bearer token and request ownership header | Register or refresh the host's request |
| `DELETE /api/v1/support/checkin/<device_id>` | Client bearer token and matching ownership header | Remove the host's request |

For check-ins and cancellation, use an `X-Support-Request-ID` header containing 32 cryptographically random bytes as 64 lowercase hexadecimal characters. Reuse the ID throughout that request's lifetime. Hosts supply their nine-digit device ID and six-character ASCII alphanumeric temporary password. Queue records always require the host's approval. Each successful check-in returns the assigned `queue_type` and the host’s current one-based FIFO `queue_position` within that queue. Position 1 means the request is first in the queue.

## Optional Gemini chat and voice

Set `GEMINI_API_KEY` in the service environment to enable chat and voice. Install `websockets==16.0` for live voice when running outside Docker. The defaults are `gemini-3.8-flash` and `gemini-4-live`, configurable via `GEMINI_CHAT_MODEL` and `GEMINI_LIVE_MODEL`. The provider receives user-submitted chat or voice and the support instructions. The service does not include queue records, bearer tokens or device access passwords in provider requests.

The routes below require the client bearer token. Requests and responses use JSON. The status route reports whether the server has AI configured without making a provider request.

| Method and path | Request | Response |
| --- | --- | --- |
| `GET /api/v1/support/ai/status` | — | `{"enabled":true}` or `{"enabled":false}` |
| `POST /api/v1/support/ai/chat` | `{"messages":[{"role":"user","text":"…"}]}` | `{"reply":"…"}` |
| `POST /api/v1/support/ai/live/start` | `{}` | `{"session_id":"…"}` |
| `POST /api/v1/support/ai/live/exchange` | `{"session_id":"…","audio":"…"}` | `{"audio":"…","interrupted":false}` |
| `POST /api/v1/support/ai/live/stop` | `{"session_id":"…"}` | `{"ok":true}` |

Chat history alternates `user` and `assistant`, ending with `user`. Each message and reply is limited to 4,096 characters. For voice, send up to 400 ms of base64-encoded, little-endian 16 kHz mono PCM16 per exchange and allow at least 35 ms between exchanges. Send an empty audio string while muted. Responses contain up to 400 ms of little-endian 24 kHz mono PCM16, or an empty string. Discard pending playback when `interrupted` is true. Sessions expire after 25 seconds without an exchange or 15 minutes in total. The server supports up to four concurrent live sessions.

## Distribute a support client

Copy `support.example.json` to `support.json` next to the Windows or Linux executable, or into `CrossDesk.app/Contents/Resources/` on macOS. Set your own gateway, call-home URL and client token. In the technician's CrossDesk client, configure the same call-home URL and the technician token under **Settings → Support Call-Home**, then open **Queue**. The user at the host must approve the connection.

Run `python3 -m unittest discover -s tools/support-callhome -v` for the offline server tests.
