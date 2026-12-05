# CrossDesk CLI

CrossDesk's terminal controller client, with source located in `apps/cli` of this repository. View remote desktops over a real MiniRTC ID session; read-only and muted by default. Includes ANSI quadrant character rendering, local zoom and pan, Kitty / Sixel graphics backends, and a custom Pi TUI extension.

## Screen Previews

<table>
  <tr>
    <th width="50%">ANSI Character View</th>
    <th width="50%">Kitty Protocol Pixel View</th>
  </tr>
  <tr>
    <td><img src="../../docs/images/cli-ansi-overview.png" width="480" alt="ANSI overview output of CrossDesk CLI showing the read-only status bar and shortcut hints" /></td>
    <td><img src="../../docs/images/cli-kitty-overview.png" width="480" alt="Kitty pixel overview output of CrossDesk CLI showing the same remote desktop" /></td>
  </tr>
</table>

Display quality depends on your terminal and window size. The default `auto` mode tries Kitty, Sixel, and ANSI in order; standard terminals can specify `--renderer ansi`, and terminals with protocol support can specify `--renderer kitty` or `--renderer sixel`. Explicit pixel modes require capability detection; adding Sixel output does not mean every Xshell version can display images—the terminal itself must also support the protocol. ANSI overview is suitable for inspecting desktop layout; switch to native detail mode to read small text.

## Installation & Connection

### Install via npm

Requires **Node.js 22 or newer** and npm. The unified entry package is [@chunkdash/crossdesk-cli](https://www.npmjs.com/package/@chunkdash/crossdesk-cli), targeting macOS / Linux (x64, arm64) and Windows (x64). Installation automatically selects the matching native binary without needing Xmake or a C++ toolchain:

```sh
npm install -g @chunkdash/crossdesk-cli@latest
crossdesk-cli doctor --json
crossdesk-cli 123456789
```

Replace the example ID with the 9-digit ID of the remote computer and enter the password at the hidden prompt. `doctor` only checks the local environment and does not initiate a connection. Run the install command above again to update to the latest version.

To run without a global install, use `npx`; the first run downloads the matching platform package:

```sh
npx @chunkdash/crossdesk-cli@latest doctor --json
npx @chunkdash/crossdesk-cli@latest 123456789
```

Please install the unified entry package and keep npm's optional dependencies—do not pass `--omit=optional`. Installing only the platform package will not register the command. For runtime requirements, migrating from legacy packages, and installation troubleshooting, see the [Installation Guide](docs/npm-distribution.md).

### Build from Source

Run the following commands from the CrossDesk repository root to build the CLI:

```sh
./apps/cli/scripts/prepare-deps.sh
xmake f -y --CROSSDESK_BUILD_DESKTOP=n --CROSSDESK_BUILD_CLI=y --USE_CUDA=n -m release
xmake build crossdesk-cli
xmake run crossdesk-cli doctor --json
xmake run crossdesk-cli 123456789 --quality high --zoom native
```

After building, you can run `build/<platform>/<arch>/release/crossdesk-cli` directly, or add that directory to your `PATH`; on Windows, the executable is named `crossdesk-cli.exe`.

### Common Connection Commands

The examples below apply to global npm installs or environments where the native binary is already in `PATH`. `crossdesk-cli <device-id> [options]` is the default way to connect, and `view <device-id>` is kept as a compatibility alias. Replace the example device ID with a device you are authorized to access; enter the password via the hidden prompt:

```sh
crossdesk-cli 123456789 --renderer kitty
crossdesk-cli 123456789 --renderer sixel --fps 8
crossdesk-cli 123456789 --renderer ansi --zoom native
crossdesk-cli 123456789 --quality balanced --fps 8
crossdesk-cli 123456789 --display 1
```

By default, it requests `high` quality (up to 1920 × 1080) with a clarity-first policy; `--display` indices start at `0`. Interactive CLI targets 30 FPS locally by default, and remote frame pacing adapts to output time; an explicit `--fps` fixes the target and corresponding preview request, prioritizing resolution at all frame rates. Actual visual quality and frame rate still depend on the device, terminal, and link. For more options, see the [Main README](../../README.md#cli) and [Terminal User Guide](docs/terminal-client.md).

## Viewing, Control & Exit

| Action | Keybinding |
| --- | --- |
| Enable remote control | Press `c` in read-only mode |
| Zoom | In read-only or local command mode, press `+` / `=` / `-` centered at the mouse cursor; scroll wheel also works in read-only mode |
| Return to full view | Press `f` in read-only or local command mode to reset zoom, pan, and native detail mode |
| Pan | In read-only or local command mode, use arrow keys or `i` up, `j` left, `k` down, `l` right |
| Native detail | Click the target location in read-only mode, or start with `--zoom native` |
| Pause remote input & enter local command mode | `Ctrl+]` |
| Choose control state upon returning | Press `c` in local command mode, then press `Esc` / `Ctrl+C` to return |
| Disconnect & exit | Press `q` / `Ctrl+C` in read-only mode; in control mode press `Ctrl+]` first, then `q` |

Zooming tries to keep the content under the mouse cursor in place; when no valid mouse position is available, it uses the current center. The bottom status bar adapts to the mode and terminal width, showing `Zoom at mouse` for cursor-anchored zoom and `Full view` / `Full` when returning to overview.

Local command mode persists across zooming, panning, and pressing `c` until you exit it manually. In this mode, the mouse only updates the zoom anchor; clicks and scroll wheel events do not perform view actions. In control mode, `Ctrl+T`, `Ctrl+C`, and regular keys are forwarded to the remote machine. Pressing `Ctrl+]` again also exits local command mode; if returning to control mode, that key combination is also sent to the remote machine.

## Scope & Additional Help

The CLI only controls the remote computer and does not provide audio playback, file transfer, clipboard sync, or direct IP connections, nor can it connect to computers with trusted-device restrictions enabled. The remote host needs an active desktop session, and self-hosted servers must support CLI ephemeral identities.

- [Terminal User Guide](docs/terminal-client.md): Options, display, input, Pi extension, and troubleshooting.
- [npm Installation & Distribution](docs/npm-distribution.md): Platform requirements, legacy migration, packaging, and publishing.
- [Compatibility & Limitations](docs/validation.md): Confirmed scope across platforms and terminals.
- [MCP Usage Guide](../mcp/README.md): Operate a remote desktop via an Agent with live monitoring.
- [Automation Protocol](docs/automation-protocol.md) / [Terminal Bridge Protocol](docs/bridge-protocol.md): Integrate with scripts, applications, or custom terminal UIs.
- [Source & License Information](docs/source-provenance.md).
