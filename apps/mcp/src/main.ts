#!/usr/bin/env node
import { parseArgs } from "node:util";
import { VERSION } from "./version.js";
import { createInterface } from "node:readline/promises";
import { Writable } from "node:stream";
import {
  serveStdio,
  StdioServerTransport,
} from "@modelcontextprotocol/server/stdio";
import { DeviceStore, type Device } from "./store.js";
import { Sessions } from "./sessions.js";
import { BrowserPanel, pairBrowser, openURL } from "./browser.js";
import { createServer } from "./server.js";
import { TerminalPanel } from "./terminal.js";
import { terminalView } from "./terminal-view.js";
import {
  panel,
  browserLaunch,
  parse,
  Failure,
  failure,
  uiConnect,
  videoOptions,
  unlockPassword,
  type Panel,
} from "./common.js";

async function readStdinLines(): Promise<string[]> {
  const chunks: Buffer[] = [];
  for await (const chunk of process.stdin) {
    chunks.push(typeof chunk === "string" ? Buffer.from(chunk) : chunk);
  }
  const text = Buffer.concat(chunks).toString("utf8");
  const lines = text.split(/\r?\n/);
  if (lines.length && lines[lines.length - 1] === "") lines.pop();
  return lines;
}

interface NonInteractiveSetupOptions {
  alias?: string;
  "device-id"?: string;
  server?: string;
  port?: string;
  authorization?: string;
  password?: string;
  "password-stdin"?: boolean;
  "password-env"?: string;
  "unlock-password"?: string;
  "unlock-password-stdin"?: boolean;
  "unlock-password-env"?: string;
  replace?: boolean;
  json?: boolean;
}

async function setupNonInteractive(
  store: DeviceStore,
  opts: NonInteractiveSetupOptions,
) {
  const name = opts.alias?.trim();
  if (!name) {
    throw new Failure(
      "INVALID_ARGUMENT",
      false,
      false,
      "--alias is required for non-interactive setup.",
    );
  }

  const passwordSources = [
    opts.password !== undefined,
    Boolean(opts["password-stdin"]),
    opts["password-env"] !== undefined,
  ].filter(Boolean).length;
  if (passwordSources > 1) {
    throw new Failure(
      "INVALID_ARGUMENT",
      false,
      false,
      "Specify at most one of --password, --password-stdin, or --password-env.",
    );
  }

  const unlockSources = [
    opts["unlock-password"] !== undefined,
    Boolean(opts["unlock-password-stdin"]),
    opts["unlock-password-env"] !== undefined,
  ].filter(Boolean).length;
  if (unlockSources > 1) {
    throw new Failure(
      "INVALID_ARGUMENT",
      false,
      false,
      "Specify at most one of --unlock-password, --unlock-password-stdin, or --unlock-password-env.",
    );
  }

  let stdinLines: string[] = [];
  if (opts["password-stdin"] || opts["unlock-password-stdin"]) {
    stdinLines = await readStdinLines();
  }
  let stdinCursor = 0;

  let password: string | undefined;
  if (opts.password !== undefined) {
    password = opts.password;
  } else if (opts["password-stdin"]) {
    if (stdinCursor >= stdinLines.length) {
      throw new Failure(
        "INVALID_ARGUMENT",
        false,
        false,
        "Missing access password on stdin.",
      );
    }
    password = stdinLines[stdinCursor++];
  }

  let unlockSecret: string | undefined;
  if (opts["unlock-password"] !== undefined) {
    unlockSecret = parse(unlockPassword, opts["unlock-password"]);
  } else if (opts["unlock-password-stdin"]) {
    if (stdinCursor >= stdinLines.length) {
      throw new Failure(
        "INVALID_ARGUMENT",
        false,
        false,
        "Missing unlock password on stdin.",
      );
    }
    unlockSecret = parse(unlockPassword, stdinLines[stdinCursor++]);
  }

  const config = await store.config();
  const previous = config.devices.find((d) => d.alias === name);
  const device = opts["device-id"]?.trim() ?? previous?.device_id;
  if (!device) {
    throw new Failure(
      "INVALID_ARGUMENT",
      false,
      false,
      "--device-id is required when adding a new device.",
    );
  }

  const server = opts.server?.trim() || previous?.server || config.server;
  const port =
    opts.port !== undefined
      ? Number(opts.port)
      : (previous?.port ?? config.port);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new Failure("INVALID_ARGUMENT", false, false, "Invalid --port.");
  }

  let authorization = previous?.authorization;
  if (opts.authorization !== undefined) {
    if (opts.authorization === "none") {
      authorization = undefined;
    } else if (
      opts.authorization === "observe" ||
      opts.authorization === "control"
    ) {
      authorization = opts.authorization;
    } else {
      throw new Failure(
        "INVALID_ARGUMENT",
        false,
        false,
        "--authorization must be none, observe, or control.",
      );
    }
  }

  parse(uiConnect, {
    device_id: device,
    label: name,
    server,
    port,
    password,
  });

  const d: Device = {
    alias: name,
    device_id: device,
    server,
    port,
    ...(authorization ? { authorization } : {}),
    ...(opts["password-env"]
      ? {
          credential: "environment" as const,
          environment_variable: opts["password-env"],
        }
      : password === undefined && previous?.credential
        ? {
            credential: previous.credential,
            ...(previous.environment_variable
              ? { environment_variable: previous.environment_variable }
              : {}),
          }
        : {}),
    ...(opts["unlock-password-env"]
      ? {
          unlock_credential: "environment" as const,
          unlock_environment_variable: opts["unlock-password-env"],
        }
      : unlockSecret === undefined && previous?.unlock_credential
        ? {
            unlock_credential: previous.unlock_credential,
            ...(previous.unlock_environment_variable
              ? {
                  unlock_environment_variable:
                    previous.unlock_environment_variable,
                }
              : {}),
          }
        : {}),
  };

  await store.save(d, password, unlockSecret, "device", Boolean(opts.replace));
  password = undefined;
  unlockSecret = undefined;

  const savedEntry = {
    saved: true,
    device_alias: d.alias,
    device_id: d.device_id,
    server: d.server,
    port: d.port,
    authorization: d.authorization ?? "none",
    credential_provider:
      d.credential ?? (opts.password !== undefined || opts["password-stdin"] ? "keyring" : "none"),
    unlock_credential_provider:
      d.unlock_credential ??
      (opts["unlock-password"] !== undefined || opts["unlock-password-stdin"]
        ? "keyring"
        : "none"),
  };
  if (opts.json) {
    process.stdout.write(`${JSON.stringify(savedEntry)}\n`);
  } else {
    process.stdout.write(
      `Saved ${savedEntry.device_alias} (${savedEntry.device_id} @ ${savedEntry.server}:${savedEntry.port}, auth=${savedEntry.authorization}, credential=${savedEntry.credential_provider}).\n`,
    );
  }
}

async function setup(store: DeviceStore, view?: string) {
  if (!process.stdin.isTTY || !process.stdout.isTTY)
    throw new Failure("SETUP_REQUIRES_TERMINAL");
  if (view) {
    const url = await pairBrowser(store.directory, view);
    if (!url) throw new Failure("PANEL_NOT_FOUND");
    if (await openURL(url)) process.stdout.write("Browser pairing page opened.\n");
    else
      process.stdout.write(
        `Open this one-time link in your local browser (valid for 60s, do not paste into chat):\n${url}\n`,
      );
    return;
  }
  let hidden = false;
  const output = new Writable({
    write(chunk, _encoding, done) {
      if (!hidden) process.stdout.write(chunk);
      done();
    },
  });
  const rl = createInterface({
    input: process.stdin,
    output,
    terminal: true,
    historySize: 0,
  });
  const question = async (label: string) => (await rl.question(label)).trim();
  try {
    const config = await store.config();
    process.stdout.write(
      "CrossDesk MCP · Local Device Setup\nPasswords are stored only in the system keychain, never in the config file.\n",
    );
    const name = await question("Device alias: ");
    const previous = config.devices.find((d) => d.alias === name);
    const device = previous?.device_id ?? (await question("9-digit device ID: "));
    const server =
      previous?.server ??
      ((await question(`Server [${config.server}]: `)) || config.server);
    const port =
      previous?.port ??
      Number((await question(`Port [${config.port}]: `)) || config.port);
    const permission = await question(
      "Allow future automatic connections? [n / observe / control]: ",
    );
    const environment = await question(
      "Password environment variable name (leave blank for system keychain): ",
    );
    let password: string | undefined;
    if (!environment) {
      hidden = true;
      process.stdout.write("Access password (hidden, optional): ");
      try {
        password = await rl.question("");
      } finally {
        hidden = false;
        process.stdout.write("\n");
      }
    }
    parse(uiConnect, {
      device_id: device,
      label: name,
      server,
      port,
      password,
    });
    const d: Device = {
      alias: name,
      device_id: device,
      server,
      port,
      ...(permission === "observe" || permission === "control"
        ? { authorization: permission }
        : {}),
      ...(environment
        ? { credential: "environment", environment_variable: environment }
        : {}),
      ...(previous?.unlock_credential ? {
        unlock_credential: previous.unlock_credential,
        unlock_environment_variable: previous.unlock_environment_variable,
      } : {}),
    };
    let unlockSecret: string | undefined;
    if ((await question("Configure lock screen password for automatic unlock? [y/N]: ")).toLowerCase() === "y") {
      const variable = await question("Lock screen password env var name (leave blank for system keychain): ");
      if (variable) {
        d.unlock_credential = "environment";
        d.unlock_environment_variable = variable;
      } else {
        hidden = true;
        process.stdout.write("System lock screen password (hidden): ");
        try { unlockSecret = parse(unlockPassword, await rl.question("")); }
        finally { hidden = false; process.stdout.write("\n"); }
      }
    }
    await store.save(d, password, unlockSecret);
    password = undefined;
    unlockSecret = undefined;
    process.stdout.write(
      "Saved. The Agent can now call crossdesk_list_devices; auto-connect still requires valid authorization and credentials.\n",
    );
  } finally {
    hidden = false;
    rl.close();
  }
}
async function main() {
  const { values, positionals } = parseArgs({
    allowPositionals: true,
    strict: true,
    options: {
      stdio: { type: "boolean" },
      panel: { type: "string" },
      "browser-launch": { type: "string" },
      "video-path": { type: "string" },
      "video-decoder": { type: "string" },
      "config-dir": { type: "string" },
      "native-binary": { type: "string" },
      "open-panel": { type: "boolean" },
      view: { type: "string" },
      "cell-aspect": { type: "string" },
      alias: { type: "string" },
      "device-id": { type: "string" },
      server: { type: "string" },
      port: { type: "string" },
      authorization: { type: "string" },
      password: { type: "string" },
      "password-stdin": { type: "boolean" },
      "password-env": { type: "string" },
      "unlock-password": { type: "string" },
      "unlock-password-stdin": { type: "boolean" },
      "unlock-password-env": { type: "string" },
      replace: { type: "boolean" },
      json: { type: "boolean" },
      help: { type: "boolean" },
      version: { type: "boolean" },
    },
  });
  if (values.version) {
    process.stdout.write(`${VERSION}\n`);
    return;
  }
  if (values.help || !positionals.length) {
    process.stdout.write(
      "crossdesk-mcp serve --stdio [--panel auto|apps|browser|terminal|off] [--browser-launch auto|host|system] [--video-path browser|minirtc] [--video-decoder auto|software] [--config-dir directory]\nDefaults: --panel=auto --browser-launch=auto (Codex/DeepSeek Harness: host sidebar browser; other clients: local environment/system browser)\nExplicit host sidebar: --panel=browser --browser-launch=host\nSystem browser: --panel=browser --browser-launch=system\ncrossdesk-mcp view --view VIEW_ID [--config-dir directory] [--cell-aspect 0.5]\ncrossdesk-mcp list [--config-dir directory] [--json]\ncrossdesk-mcp setup [--config-dir directory]\ncrossdesk-mcp setup --alias NAME --device-id 9DIGITS [--server HOST] [--port PORT] [--authorization none|observe|control] [--password-stdin|--password PASS|--password-env VAR] [--unlock-password-stdin|--unlock-password PASS|--unlock-password-env VAR] [--replace] [--json] [--config-dir directory]\ncrossdesk-mcp setup --open-panel --view VIEW_ID [--config-dir directory]\nDevelopment: --native-binary /absolute/path/to/crossdesk-cli\n",
    );
    return;
  }
  if (positionals.length !== 1 || !["serve", "setup", "view", "list"].includes(positionals[0]!))
    throw new Failure("INVALID_COMMAND");
  const store = new DeviceStore(
    values["config-dir"] ?? process.env.CROSSDESK_MCP_CONFIG_DIR,
  );
  await store.initialize();
  if (positionals[0] === "list") {
    const devices = await store.list();
    if (values.json) {
      process.stdout.write(`${JSON.stringify(devices, null, 2)}\n`);
    } else {
      for (const d of devices) {
        process.stdout.write(
          `${d.device_alias}\t${d.device_id}\t${d.server}:${d.port}\t${d.authorization}\t${d.credential_provider}\n`,
        );
      }
    }
    return;
  }
  if (positionals[0] === "view") {
    if (!values.view) throw new Failure("VIEW_REQUIRED");
    await terminalView(store.directory, values.view, Number(values["cell-aspect"] ?? 0.5));
    return;
  }
  if (positionals[0] === "setup") {
    if (values["open-panel"] && !values.view)
      throw new Failure("VIEW_REQUIRED");
    const nonInteractive =
      !values["open-panel"] &&
      (values.alias !== undefined ||
        values["device-id"] !== undefined ||
        values.server !== undefined ||
        values.port !== undefined ||
        values.authorization !== undefined ||
        values.password !== undefined ||
        Boolean(values["password-stdin"]) ||
        values["password-env"] !== undefined ||
        values["unlock-password"] !== undefined ||
        Boolean(values["unlock-password-stdin"]) ||
        values["unlock-password-env"] !== undefined ||
        Boolean(values.replace) ||
        Boolean(values.json));
    if (nonInteractive) {
      await setupNonInteractive(store, values);
    } else {
      await setup(store, values["open-panel"] ? values.view : undefined);
    }
    return;
  }
  if (!values.stdio) throw new Failure("STDIO_REQUIRED");
  const config = await store.config();
  const policy: Panel = parse(
    panel,
    values.panel ?? config.panel,
  );
  const launch = parse(browserLaunch, values["browser-launch"] ?? "auto");
  // Other explicit panel policies do not use the browser launch default.
  // auto resolves per client when a browser panel is opened.
  if (values["browser-launch"] === "host" && !["auto", "browser"].includes(policy))
    throw new Failure("BROWSER_LAUNCH_REQUIRES_BROWSER");
  const sessions = new Sessions(
    store,
    policy,
    values["native-binary"] ?? process.env.CROSSDESK_NATIVE_BINARY,
    parse(videoOptions, {
      decode_path: values["video-path"] ?? config.video.decode_path,
      decoder: values["video-decoder"] ?? config.video.decoder,
    }),
  );
  const browser = new BrowserPanel(sessions, launch);
  const terminal = new TerminalPanel(sessions);
  const handle = serveStdio(() => createServer(sessions, browser, terminal), {
    transport: new StdioServerTransport(),
    onerror: () => process.stderr.write("crossdesk-mcp: protocol error\n"),
  });
  let closing = false;
  const close = async () => {
    if (closing) return;
    closing = true;
    await terminal.close();
    await browser.close();
    await sessions.close();
    await handle.close();
  };
  process.stdin.once("end", () => {
    void close();
  });
  for (const signal of ["SIGINT", "SIGTERM", "SIGHUP"] as const)
    process.once(signal, () => {
      void close().finally(() => {
        process.exitCode = 0;
      });
    });
  process.once("uncaughtException", () => {
    process.stderr.write("crossdesk-mcp: INTERNAL_ERROR\n");
    void close().finally(() => {
      process.exitCode = 1;
    });
  });
}
main().catch((error) => {
  const result = failure(error);
  process.stderr.write(`crossdesk-mcp: ${result.code}${result.reason ? ` (${result.reason})` : ""}\n`);
  process.exitCode = 1;
});
