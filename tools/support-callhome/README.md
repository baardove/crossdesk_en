# CrossDesk Support Call-Home Server

Lightweight zero-dependency HTTP service that receives live check-ins from **CrossDesk Support** (host-only) clients and feeds the **Support** queue inside DeskHub.

## Endpoints

- `GET /healthz` — returns `{"ok": true, "waiting": <count>}`
- `POST /api/v1/support/checkin` — registers/refreshes a waiting Support host (`device_id`, `password`, `host_name`, `user_name`, `note`, `gateway_host`, `gateway_port`, `self_hosted`, `platform`, `version`, `require_approval`)
- `DELETE /api/v1/support/checkin/<device_id>` — removes a Support host cleanly on exit
- `GET /api/v1/support/queue` — returns `{"requests": [...]}` sorted newest-first

## Running Standalone

```bash
SUPPORT_PORT=9100 SUPPORT_TOKEN=my-secret-token python3 tools/support-callhome/server.py
```

## Running with Docker

```bash
docker build -t crossdesk-support-callhome tools/support-callhome
docker run -d --name crossdesk-support-callhome \
  -p 9100:9100 \
  -e SUPPORT_TOKEN=my-secret-token \
  crossdesk-support-callhome
```

Put it behind TLS (Caddy or Nginx) alongside your `crossdesk-server` gateway before exposing it over the Internet.

## Distributing a Support Client

1. Copy `support.example.json` to `support.json` next to `CrossDesk.exe` (Windows), inside `CrossDesk.app/Contents/Resources/support.json` (macOS), or next to `crossdesk` (Linux), **or** build a dedicated host-only binary with `xmake f --CROSSDESK_SUPPORT_ONLY=y`.
2. Users can also launch any build in Support Mode via CLI:
   ```bash
   crossdesk --support --support-gateway crossdesk.example.com:9099 --support-call-home https://support-queue.example.com --support-token my-secret-token
   ```
3. In the technician's CrossDesk client, open **Settings → Support Call-Home (DeskHub Queue)**, enter the Call-Home URL and optional Auth Token, save, and open **DeskHub → Support**.
4. Clicking **Connect** connects via the host's predefined gateway; the user at the host must click **Accept** before any screen or input is shared.
