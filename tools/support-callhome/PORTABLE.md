# Portable CrossDesk Support

The dedicated Support build opens the host-only support screen. On macOS, open
**CrossDesk Support.app** from the extracted ZIP. On Windows, extract the entire
ZIP and run **CrossDeskSupport.exe** alongside its DLLs. The Support app uses
its own profile and can receive help only.

## Request help

1. Check **Your display name**. It defaults to your computer login. Type a
   different name to share with technicians, or clear the field to restore the
   default. Technicians can change their own name in **Settings → General** in
   the full app.
2. Suggest a team, describe the issue or do both, then choose **Request help**.
   The server assigns a queue. The green message shows your queue and position
   at the last check-in. If a technician transfers your request, the message
   updates at the next check-in.
3. Check the connection ID with your technician before accepting. Display
   names are chosen by users. Each voice call needs separate approval.

## Prepare a profile

Start with [support.example.json](support.example.json). Set the gateway and
the HTTPS Call-Home URL for your support environment. Keep
`require_host_approval` enabled. Set `call_home_token` to the **check-in-only**
client token. The technician token stays on the operator side. Keep the profile
and any ZIP containing its token in private distribution channels.

On macOS, the configured profile is bundled at
`CrossDesk Support.app/Contents/Resources/support.json`. On Windows,
`support.json` belongs beside `CrossDeskSupport.exe`. A public GitHub Actions
run leaves the token empty. Fill it in privately after extraction. In a private
repository, the optional Windows Support workflow reads
`CROSSDESK_SUPPORT_CHECKIN_TOKEN` and uploads the ZIP separately from the
standard Windows builds. It keeps the Support artifact for one day.

## Build the arm64 macOS ZIP

From the repository root, build the dedicated Support edition into
`build-support` with the current fork version and automatic version bumps
disabled during compilation.

```sh
CROSSDESK_NO_BRANCH_BUMP=1 xmake f -o build-support -p macosx -a arm64 -m release \
  --CROSSDESK_PORTABLE=true --CROSSDESK_SUPPORT_ONLY=true -y
CROSSDESK_NO_BRANCH_BUMP=1 xmake build crossdesk
apps/desktop/scripts/macos/pkg_support_arm64.sh /path/to/private/support.json
```

The script verifies the embedded version and Support build marker and writes
`dist/crossdesk-macos-arm64-support-<full-version>.zip`. The app supports macOS
14.0 or later and has an ad-hoc signature. For devices managed by Gatekeeper
policy, use an approved distribution method.
