import { createHash } from "node:crypto";
import {
  mkdir,
  readFile,
  writeFile,
  rename,
  unlink,
  open,
  chmod,
} from "node:fs/promises";
import { homedir } from "node:os";
import { join, resolve } from "node:path";
import { z } from "zod";
import {
  alias,
  host,
  language,
  mode,
  panel,
  videoOptions,
  Failure,
  parse,
  token,
  unlockPassword,
  type Data,
  type Language,
} from "./common.js";

const deviceSchema = z.strictObject({
  alias,
  device_id: z.string().regex(/^\d{9}$/),
  server: host,
  port: z.int().min(1).max(65535),
  invert_wheel: z.boolean().optional(),
  authorization: mode.optional(),
  credential: z.enum(["keyring", "environment"]).optional(),
  environment_variable: z
    .string()
    .regex(/^[A-Z][A-Z0-9_]{0,127}$/)
    .optional(),
  unlock_credential: z.enum(["keyring", "environment"]).optional(),
  unlock_environment_variable: z.string().regex(/^[A-Z][A-Z0-9_]{0,127}$/).optional(),
});
export type Device = z.infer<typeof deviceSchema>;
// One malformed address accepted by an older release must not prevent startup
// or access to other devices. Sessions checks it again before connecting.
const storedHost = host.or(z.string().max(253).regex(/^[a-zA-Z0-9.:-]+$/));
const configSchema = z.strictObject({
  version: z.literal(1),
  language: language.default("en"),
  panel: panel.default("auto"),
  video: videoOptions.prefault({}),
  server: storedHost.default("api.crossdesk.cn"),
  port: z.int().min(1).max(65535).default(9099),
  devices: z.array(deviceSchema.extend({ server: storedHost })).max(256),
});
export type Config = z.infer<typeof configSchema>;

function mapDesktopLanguageCode(raw: number): Language {
  // Mirrors ConfigCenter::LanguageFromSetting (kSystemLanguageSetting = 10).
  if (raw === 0 || raw === 3) return "zh-CN";
  if (raw === 13) return "nb"; // LANGUAGE::NORWEGIAN (12) stored as 12 + 1
  if (raw === 10) {
    const locale = (
      process.env.LC_ALL ||
      process.env.LC_MESSAGES ||
      process.env.LANG ||
      Intl.DateTimeFormat().resolvedOptions().locale ||
      "en"
    ).toLowerCase();
    if (locale.startsWith("nb") || locale.startsWith("no") || locale.startsWith("nn")) {
      return "nb";
    }
    if (locale.startsWith("zh")) return "zh-CN";
    return "en";
  }
  return "en";
}

async function readDesktopAppLanguage(): Promise<Language> {
  const candidates: string[] = [];
  if (process.platform === "win32") {
    const localAppData = process.env.LOCALAPPDATA;
    if (localAppData) {
      candidates.push(join(localAppData, "crossdesk", "config.ini"));
      candidates.push(join(localAppData, "CrossDesk", "config.ini"));
    }
  } else {
    const cacheHome = process.env.XDG_CACHE_HOME || join(homedir(), ".cache");
    candidates.push(join(cacheHome, "crossdesk", "config.ini"));
    candidates.push(join(cacheHome, "CrossDesk", "config.ini"));
  }
  for (const iniPath of candidates) {
    try {
      const content = await readFile(iniPath, "utf8");
      const match = content.match(/^\s*language\s*=\s*(-?\d+)\s*$/m);
      if (match) {
        return mapDesktopLanguageCode(Number(match[1]));
      }
    } catch {
      // Ignore missing or unreadable desktop config.ini; default to English.
    }
  }
  return "en";
}

export class DeviceStore {
  readonly directory: string;
  readonly file: string;
  constructor(directory?: string) {
    this.directory = resolve(
      directory ?? join(homedir(), ".config", "crossdesk", "mcp"),
    );
    this.file = join(this.directory, "devices.json");
  }
  async initialize() {
    await mkdir(this.directory, { recursive: true, mode: 0o700 });
    if (process.platform !== "win32") await chmod(this.directory, 0o700);
    await mkdir(join(this.directory, "logs"), { recursive: true, mode: 0o700 });
  }
  async config(): Promise<Config> {
    try {
      const raw = JSON.parse(await readFile(this.file, "utf8"));
      if (raw && typeof raw === "object" && !("language" in raw)) {
        raw.language = await readDesktopAppLanguage();
      }
      return parse(configSchema, raw);
    } catch (error) {
      if ((error as NodeJS.ErrnoException).code === "ENOENT") {
        const desktopLang = await readDesktopAppLanguage();
        return configSchema.parse({ version: 1, language: desktopLang, devices: [] });
      }
      throw new Failure("CONFIG_INVALID");
    }
  }
  async list(): Promise<Data[]> {
    return (await this.config()).devices.map((d) => ({
      device_alias: d.alias,
      device_id: d.device_id,
      server: d.server,
      port: d.port,
      authorization: d.authorization ?? "none",
      credential_provider: d.credential ?? "none",
      unlock_credential_provider: d.unlock_credential ?? "none",
    }));
  }
  async device(name: string): Promise<Device> {
    const d = (await this.config()).devices.find((d) => d.alias === name);
    if (!d) throw new Failure("DEVICE_NOT_FOUND");
    return d;
  }
  private account(d: Device, purpose: "connection" | "unlock") {
    const identity = [this.directory, d.server, d.port, d.device_id];
    if (purpose === "unlock") identity.push("unlock");
    return createHash("sha256")
      .update(JSON.stringify(identity))
      .digest("hex");
  }
  private async entry(d: Device, purpose: "connection" | "unlock" = "connection") {
    try {
      const { AsyncEntry } = await import("@napi-rs/keyring");
      return new AsyncEntry("crossdesk-mcp", this.account(d, purpose), {
        linux: { store: "secret-service" },
      });
    } catch {
      throw new Failure("CREDENTIAL_STORE_UNAVAILABLE");
    }
  }
  async password(d: Device, purpose: "connection" | "unlock" = "connection"): Promise<string> {
    const provider = purpose === "unlock" ? d.unlock_credential : d.credential;
    const variable = purpose === "unlock" ? d.unlock_environment_variable : d.environment_variable;
    if (provider === "environment") {
      const secret =
        variable && process.env[variable];
      if (secret !== undefined) return secret;
    } else if (provider === "keyring") {
      try {
        const secret = await (await this.entry(d, purpose)).getPassword();
        if (secret !== null) return secret;
      } catch {
        throw new Failure("CREDENTIAL_STORE_UNAVAILABLE");
      }
    }
    throw new Failure(purpose === "unlock" ? "UNLOCK_CREDENTIAL_REQUIRED" : "AUTH_REQUIRED");
  }
  private async writeConfig(config: Config) {
    const temporary = `${this.file}.${token()}.tmp`;
    try {
      await writeFile(temporary, JSON.stringify(config, null, 2) + "\n", {
        mode: 0o600,
        flag: "wx",
      });
      await rename(temporary, this.file);
    } finally {
      await unlink(temporary).catch(() => {});
    }
  }
  async saveWheelDirection(d: Device, inverted: boolean) {
    const release = await this.lock("config");
    try {
      const config = await this.config();
      const saved = config.devices.find(item => item.alias === d.alias && item.device_id === d.device_id &&
        item.server === d.server && item.port === d.port);
      // Unsaved connections keep their preference only for the active session.
      if (!saved || !!saved.invert_wheel === inverted) return;
      if (inverted) saved.invert_wheel = true;
      else delete saved.invert_wheel;
      await this.writeConfig(config);
    } finally {
      await release();
    }
  }
  async save(
    d: Device,
    password?: string,
    unlockSecret?: string,
    update: "device" | "unlock" = "device",
    replace = false,
  ) {
    parse(deviceSchema, d);
    if (unlockSecret !== undefined) parse(unlockPassword, unlockSecret);
    const lock = await this.lock("config");
    const restore: Array<() => Promise<unknown>> = [];
    try {
      const config = await this.config();
      const previous = config.devices.find((item) => item.alias === d.alias);
      if (
        previous &&
        !replace &&
        (previous.device_id !== d.device_id ||
          previous.server !== d.server ||
          previous.port !== d.port)
      )
        throw new Failure("DEVICE_ALIAS_CONFLICT");
      if (update === "unlock") {
        if (!previous) throw new Failure("SAVE_DEVICE_REQUIRED");
        d = { ...previous };
      }
      if (previous) d.invert_wheel = previous.invert_wheel;
      if (password !== undefined) {
        d.credential = "keyring";
        delete d.environment_variable;
      }
      // Keep separately configured system credentials when updating connection settings.
      if (previous && !d.unlock_credential) {
        d.unlock_credential = previous.unlock_credential;
        d.unlock_environment_variable = previous.unlock_environment_variable;
      }
      if (unlockSecret !== undefined) {
        d.unlock_credential = "keyring";
        delete d.unlock_environment_variable;
      }
      config.devices = [
        ...config.devices.filter((item) => item.alias !== d.alias),
        d,
      ];
      parse(configSchema, config);
      const saveSecret = async (purpose: "connection" | "unlock", secret: string) => {
        try {
          const entry = await this.entry(d, purpose);
          const previous = await entry.getPassword();
          restore.push(() => previous === null ? entry.deletePassword() : entry.setPassword(previous));
          await entry.setPassword(secret);
        } catch { throw new Failure("CREDENTIAL_STORE_UNAVAILABLE"); }
      };
      if (password !== undefined) await saveSecret("connection", password);
      if (unlockSecret !== undefined) await saveSecret("unlock", unlockSecret);
      await this.writeConfig(config);
    } catch (error) {
      let restored = true;
      for (const undo of restore.reverse()) {
        try { await undo(); } catch { restored = false; }
      }
      if (!restored) throw new Failure("CREDENTIAL_ROLLBACK_FAILED");
      throw error;
    } finally {
      await lock();
    }
  }
  async saveUnlock(d: Device, password: string) {
    await this.save(d, undefined, password, "unlock");
  }
  async setLanguage(next: Language): Promise<Language> {
    const validated = parse(language, next);
    const lock = await this.lock("config");
    try {
      const config = await this.config();
      config.language = validated;
      parse(configSchema, config);
      const temporary = `${this.file}.${token()}.tmp`;
      try {
        await writeFile(temporary, JSON.stringify(config, null, 2) + "\n", {
          mode: 0o600,
          flag: "wx",
        });
        await rename(temporary, this.file);
      } finally {
        await unlink(temporary).catch(() => {});
      }
      return validated;
    } finally {
      await lock();
    }
  }
  async lock(name: string): Promise<() => Promise<void>> {
    const path = join(
      this.directory,
      `lock-${createHash("sha256").update(name).digest("hex").slice(0, 24)}`,
    );
    for (let attempt = 0; attempt < 2; ++attempt) {
      try {
        const handle = await open(path, "wx", 0o600);
        await handle.writeFile(String(process.pid));
        await handle.close();
        let released = false;
        return async () => {
          if (released) return;
          released = true;
          await unlink(path).catch(() => {});
        };
      } catch (error) {
        if ((error as NodeJS.ErrnoException).code !== "EEXIST")
          throw new Failure("CONFIG_WRITE_FAILED");
        const pid = Number(await readFile(path, "utf8").catch(() => "0"));
        if (!Number.isSafeInteger(pid) || pid < 1)
          throw new Failure("DEVICE_BUSY");
        try {
          process.kill(pid, 0);
          throw new Failure("DEVICE_BUSY");
        } catch (e) {
          if ((e as NodeJS.ErrnoException).code !== "ESRCH")
            throw new Failure("DEVICE_BUSY");
        }
        await unlink(path).catch(() => {});
      }
    }
    throw new Failure("DEVICE_BUSY");
  }
}
