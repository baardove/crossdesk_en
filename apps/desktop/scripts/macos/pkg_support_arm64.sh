#!/usr/bin/env bash
set -euo pipefail
umask 077

if [[ $# -ne 1 || ! -f "$1" ]]; then
    echo "Usage: $0 <private-support.json>" >&2
    exit 2
fi
CONFIG_PATH="$1"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../../../.." && pwd)"
BUILD_DIR="$PROJECT_ROOT/build-support/macosx/arm64/release"
BINARY="$BUILD_DIR/crossdesk"

if [[ ! -x "$BINARY" || ! -f "$BUILD_DIR/libslint_cpp.dylib" ]]; then
    echo "Build the dedicated arm64 Support edition in build-support first." >&2
    exit 1
fi
if [[ "$(DYLD_LIBRARY_PATH="$BUILD_DIR" "$BINARY" --support-edition)" != "support" ]]; then
    echo "The dedicated build does not identify itself as the Support edition." >&2
    exit 1
fi

FULL_VERSION="$(python3 "$PROJECT_ROOT/scripts/version.py" show branch --field full)"
BASE_VERSION="${FULL_VERSION%%-BOM-branch-*}"
python3 - "$CONFIG_PATH" "$BINARY" "$FULL_VERSION" <<'PY'
import ipaddress
import json
import pathlib
import re
import sys
from urllib.parse import urlsplit

def fail(message):
    raise SystemExit(message)

def valid_host(host):
    if not host:
        return False
    try:
        ipaddress.ip_address(host)
        return True
    except ValueError:
        return len(host) <= 253 and all(
            re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?", label)
            for label in host.rstrip(".").split(".")
        )

def parse_url(value):
    if not isinstance(value, str) or any(c.isspace() or ord(c) < 32 or c in "?#\\" for c in value):
        return None
    try:
        result = urlsplit(value)
        if not valid_host(result.hostname) or result.username is not None or result.password is not None:
            return None
        if result.port is not None and not 1 <= result.port <= 65535:
            return None
        return result
    except ValueError:
        return None

try:
    config = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding="utf-8-sig"))
except (OSError, ValueError):
    fail("The Support configuration must be a readable JSON file.")
allowed = {
    "enabled", "lock_gateway", "require_host_approval", "title", "subtitle",
    "gateway_host", "gateway_port", "self_hosted", "call_home_url",
    "call_home_token", "default_note", "call_home_interval_sec",
}
if not isinstance(config, dict) or set(config) - allowed:
    fail("The Support configuration contains fields outside the supported profile.")
if any(config.get(key, True) is not True for key in ("enabled", "lock_gateway", "require_host_approval")):
    fail("Support packages require an enabled profile, a locked gateway, and local approval.")
gateway_host = config.get("gateway_host")
gateway_port = config.get("gateway_port")
if not isinstance(gateway_host, str) or type(gateway_port) is not int or not 1 <= gateway_port <= 65535:
    fail("Configure a private Support gateway with a valid host and port.")
gateway = parse_url(gateway_host if "://" in gateway_host else "//" + gateway_host)
if not gateway or gateway.scheme not in ("", "https", "wss") or gateway.port not in (None, gateway_port) or config.get("self_hosted") is not True:
    fail("Configure a private Support gateway with a valid host and port.")
queue = parse_url(config.get("call_home_url"))
if not queue or queue.scheme != "https":
    fail("Configure an HTTPS Support help queue.")
token = config.get("call_home_token")
if not isinstance(token, str) or not token.strip() or len(token) > 4096 or any(ord(c) < 32 for c in token):
    fail("Add the check-in-only credential to the Support profile.")
if sys.argv[3].encode() not in pathlib.Path(sys.argv[2]).read_bytes():
    fail("The Support binary does not embed the current full fork version.")
PY

WORK="$(mktemp -d "${TMPDIR:-/tmp}/crossdesk-support.XXXXXXXX")"
trap 'rm -rf "$WORK"' EXIT
APP="$WORK/CrossDesk Support.app"
CONTENTS="$APP/Contents"
mkdir -p "$CONTENTS/MacOS" "$CONTENTS/Resources"
install -m 0755 "$BINARY" "$CONTENTS/MacOS/CrossDesk"
install -m 0600 "$CONFIG_PATH" "$CONTENTS/Resources/support.json"
install -m 0644 "$PROJECT_ROOT/apps/desktop/resources/macos/crossdesk.icns" "$CONTENTS/Resources/crossdesk.icns"
cat > "$CONTENTS/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>CrossDesk Support</string>
  <key>CFBundleDisplayName</key><string>CrossDesk Support</string>
  <key>CFBundleIdentifier</key><string>cn.crossdesk.app.support</string>
  <key>CFBundleVersion</key><string>$BASE_VERSION</string>
  <key>CFBundleShortVersionString</key><string>$BASE_VERSION</string>
  <key>CrossDeskFullVersion</key><string>$FULL_VERSION</string>
  <key>CFBundleExecutable</key><string>CrossDesk</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleIconFile</key><string>crossdesk.icns</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSScreenCaptureUsageDescription</key><string>CrossDesk Support needs Screen Recording permission to share your screen with a technician.</string>
</dict>
</plist>
PLIST
/usr/libexec/PlistBuddy -c "Merge '$PROJECT_ROOT/apps/desktop/resources/macos/microphone_usage.plist'" "$CONTENTS/Info.plist"
/usr/libexec/PlistBuddy -c "Set :NSMicrophoneUsageDescription CrossDesk Support uses your microphone when you join a voice call or start AI voice help." "$CONTENTS/Info.plist"
plutil -lint "$CONTENTS/Info.plist"
xattr -cr "$APP" 2>/dev/null || true
CROSSDESK_SUPPORT_BUNDLE=1 CROSSDESK_MACOS_SIGN_IDENTITY=- \
    "$SCRIPT_DIR/bundle_app.sh" "$APP" arm64 "$BUILD_DIR/libslint_cpp.dylib"
CROSSDESK_SUPPORT_BUNDLE=1 CROSSDESK_MACOS_SIGN_IDENTITY=- \
    "$SCRIPT_DIR/verify_app.sh" "$APP" arm64
[[ "$("$CONTENTS/MacOS/CrossDesk" --support-edition)" == "support" ]]

ARCHIVE="crossdesk-macos-arm64-support-$FULL_VERSION.zip"
ditto -c -k --keepParent --norsrc "$APP" "$WORK/$ARCHIVE"
unzip -tq "$WORK/$ARCHIVE"
mkdir -p "$PROJECT_ROOT/dist"
install -m 0600 "$WORK/$ARCHIVE" "$PROJECT_ROOT/dist/$ARCHIVE"
echo "$PROJECT_ROOT/dist/$ARCHIVE"
