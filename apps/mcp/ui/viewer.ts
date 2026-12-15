import type { App } from "@modelcontextprotocol/ext-apps";
import "./viewer.css";
import { AudioPlayer } from "./audio-player.js";
import { HumanInput } from "./human-input.js";
import { VideoPlayer, type FrameInfo } from "./video-player.js";
import { PreviewPlayer } from "./preview-player.js";
import {
  DEFAULT_LANGUAGE,
  LANGUAGE_OPTIONS,
  isLanguage,
  translations,
  type Language,
  type Strings,
} from "./i18n.js";

declare const CROSSDESK_APPS: boolean;
declare const CROSSDESK_LOGO: string;
declare const CROSSDESK_MCP_VERSION: string;
type Data = Record<string, any>;
type Invoke = (name: string, args?: Data) => Promise<Data>;
const icons = {
  monitor: '<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M8 20h8m-4-4v4"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v6m0-10v1"/>',
  volume: '<path d="m11 4-6 5H2v6h3l6 5V4Zm4 4a6 6 0 0 1 0 8m3-11a10 10 0 0 1 0 14"/>',
  mouse: '<rect x="6" y="2" width="12" height="20" rx="6"/><path d="M12 2v6"/>',
  wheel: '<rect x="1" y="3" width="12" height="18" rx="6"/><path d="M7 6v4M19 4v16M16 7l3-3 3 3M16 17l3 3 3-3"/>',
  pause: '<path d="M8 5v14m8-14v14"/>',
  power: '<path d="M12 2v10m6-7a9 9 0 1 1-12 0"/>',
  expand: '<path d="M8 3H3v5m13-5h5v5M3 16v5h5m13-5v5h-5"/>',
  arrow: '<path d="M4 12h16m-6-6 6 6-6 6"/>',
  more: '<circle cx="5" cy="12" r="1"/><circle cx="12" cy="12" r="1"/><circle cx="19" cy="12" r="1"/>',
};
const icon = (name: keyof typeof icons) => `<svg class="icon icon-${name}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${icons[name]}</svg>`;

const STORAGE_LANG_KEY = "crossdesk-mcp-lang";
function readStoredLanguage(): Language {
  try {
    const stored = localStorage.getItem(STORAGE_LANG_KEY);
    if (isLanguage(stored)) return stored;
  } catch { /* ignore storage restrictions */ }
  return DEFAULT_LANGUAGE;
}
let currentLanguage: Language = readStoredLanguage();
let userSelectedLanguage = false;
function t(): Strings { return translations[currentLanguage]; }

const languageOptionsHtml = LANGUAGE_OPTIONS
  .map((opt) => `<option value="${opt.code}">${opt.label}</option>`)
  .join("");

const root = document.querySelector<HTMLDivElement>("#app")!;
root.innerHTML = `
<header class="app-header">
  <div class="brand"><img class="brand-logo" src="${CROSSDESK_LOGO}" alt="" width="24" height="24"><h1>CrossDesk</h1><span class="brand-context" id="brand-context"></span></div>
  <div class="header-right"><select id="language-select" class="language-select" aria-label="Language">${languageOptionsHtml}</select><button id="details-toggle" class="quiet" aria-expanded="false" aria-controls="sidebar">${icon("info")}<span id="details-label"></span></button><span class="connection" id="connection" role="status"><span id="connection-label"></span></span></div>
</header>
<div id="error" role="alert" hidden></div>
<main>
  <button id="details-backdrop" class="details-backdrop" tabindex="-1" hidden></button>
  <aside id="sidebar" aria-labelledby="sidebar-title">
    <div class="sidebar-heading"><h2 id="sidebar-title"></h2><button id="details-close" class="quiet icon-button">×</button></div>
    <div id="connect-form" role="form">
      <p class="authorization-note" id="authorization-note"></p>
      <fieldset id="connection-fields">
        <label for="device" id="device-label"></label><select id="device"><option value="" id="device-new-option"></option></select>
        <div id="new-device">
          <label for="device-id" id="device-id-label"></label><input id="device-id" inputmode="numeric" autocomplete="off" maxlength="11">
        </div>
        <label for="password" id="password-label"></label><div class="password-field"><input id="password" type="password" autocomplete="off" maxlength="256"><button type="button" id="password-toggle" aria-pressed="false"></button></div>
        <label for="mode" id="mode-label"></label><select id="mode" aria-describedby="mode-description"><option value="observe" id="mode-observe-option"></option><option value="control" id="mode-control-option"></option></select>
        <p class="field-hint" id="mode-description"></p>
        <details class="preferences"><summary id="preferences-summary"></summary>
          <div id="new-device-label"><label for="label"><span id="device-alias-label"></span> <span class="optional" id="device-alias-optional"></span></label><input id="label" maxlength="80"></div>
          <div class="checks">
            <label><input id="save" type="checkbox"><span id="save-label"></span></label>
            <label><input id="remember" type="checkbox" disabled><span><span id="remember-label"></span><small id="remember-hint"></small></span></label>
            <label><input id="remember-unlock" type="checkbox" disabled><span><span id="remember-unlock-label"></span><small id="remember-unlock-hint"></small></span></label>
            <label><input id="authorize" type="checkbox" disabled><span><span id="authorize-label"></span><small id="authorize-hint"></small></span></label>
          </div>
          <div id="saved-unlock-field" hidden><label for="saved-unlock-password" id="saved-unlock-label"></label><input id="saved-unlock-password" type="password" autocomplete="off" maxlength="256"></div>
        </details>
        <details id="advanced"><summary id="advanced-summary"></summary>
          <label for="server" id="server-label"></label><input id="server" value="api.crossdesk.cn" autocomplete="off">
          <div class="row"><div><label for="port" id="port-label"></label><input id="port" type="number" min="1" max="65535" value="9099"></div><div><label for="display" id="display-label"></label><input id="display" type="number" min="0" max="63" value="0"></div></div>
        </details>
      </fieldset>
      <button id="connect" type="button" class="primary" disabled><span id="connect-label"></span>${icon("arrow")}</button>
      <p class="privacy" id="privacy-note"></p>
    </div>
    <div id="session-card" hidden>
      <div class="device-card"><div class="device-icon">${icon("monitor")}</div><div class="device-identity"><strong id="session-device"></strong><span id="session-platform"></span></div></div>
      <dl class="session-details"><div id="session-device-id-row" hidden><dt id="session-device-id-dt"></dt><dd id="session-device-id"></dd></div><div><dt id="session-access-dt"></dt><dd id="session-access"></dd></div><div><dt id="session-display-dt"></dt><dd id="session-display"></dd></div><div><dt id="session-agent-dt"></dt><dd id="session-agent"></dd></div><div><dt id="session-unlock-cred-dt"></dt><dd id="session-unlock-credential"></dd></div><div id="session-unlock-row" hidden><dt id="session-unlock-status-dt"></dt><dd class="session-unlock-details"><span id="session-unlock-state"></span></dd></div></dl>
      <label class="check"><input id="recovery" type="checkbox"><span id="recovery-label"></span></label>
      <p class="session-note" id="session-note"></p>
    </div>
  </aside>
  <section class="workspace" id="workspace">
    <div class="viewer-card">
      <div class="viewer-toolbar">
        <div class="viewer-title"><h2 id="device-name"></h2><span id="agent-state" role="status"></span></div>
        <div class="viewer-controls">
          <button id="return-agent" class="soft" hidden>${icon("arrow")}<span id="return-agent-label"></span></button>
          <button id="pause" hidden disabled>${icon("pause")}<span id="pause-label"></span></button>
          <button id="more-toggle" class="quiet icon-button" aria-expanded="false" aria-controls="session-menu" aria-haspopup="dialog">${icon("more")}</button>
        </div>
      </div>
      <div id="attention" class="attention" role="status" hidden><span id="attention-text"></span><button id="unlock-open" type="button" hidden></button></div>
      <div class="screen" id="screen">
        <canvas id="frame" role="img" hidden></canvas>
        <canvas id="agent-cursor" aria-hidden="true"></canvas>
        <textarea id="remote-input" autocomplete="off" autocapitalize="off" spellcheck="false"></textarea>
        <div class="control-halo" aria-hidden="true"></div>
        <div id="empty"><div class="empty-icon">${icon("monitor")}</div><h3 id="empty-title"></h3><p id="empty-description"></p></div>
        <div class="stale" id="stale" role="status" hidden></div>
      </div>
      <div class="telemetry"><span id="video-state"></span><div class="stream-metrics"><span id="resolution">—</span><span id="fps">—</span></div><span id="session-info"></span></div>
    </div>
    <div class="video-options"><button id="video-retry" hidden></button><button id="video-browser" hidden></button></div>
    <p id="panel-status" class="panel-status" role="status" hidden></p>
  </section>
</main>
<div id="session-menu" class="session-menu" role="dialog" hidden>
  <p class="menu-caption" id="menu-caption"></p>
  <button id="focus-view" class="quiet" aria-pressed="false" disabled>${icon("expand")}<span id="focus-label"></span></button>
  <button id="take-over" class="quiet" disabled>${icon("mouse")}<span id="take-over-label"></span></button>
  <button id="invert-wheel" class="quiet" aria-pressed="false" hidden>${icon("wheel")}<span id="invert-wheel-label"></span></button>
  <div class="menu-audio"><button id="audio-play" class="quiet" aria-pressed="false" disabled>${icon("volume")}<span id="audio-label"></span></button><label class="audio-volume"><span id="volume-label"></span><input id="audio-volume" type="range" min="0" max="1" step="0.05" value="1" disabled></label></div>
  <button id="disconnect" class="quiet danger" disabled>${icon("power")}<span id="disconnect-label"></span></button>
  <p class="menu-note" id="menu-note"></p>
</div>
<dialog id="unlock-dialog" class="unlock-dialog" aria-labelledby="unlock-title" aria-describedby="unlock-status">
  <div class="unlock-dialog-header"><h2 id="unlock-title"></h2><button id="unlock-close" type="button">×</button></div>
  <p id="unlock-status" role="status"></p>
  <form id="unlock-form">
    <label for="unlock-password" id="unlock-password-label"></label><input id="unlock-password" type="password" autocomplete="off" maxlength="256" required autofocus>
    <div class="checks"><label><input id="unlock-remember" type="checkbox"><span><span id="unlock-remember-label"></span><small id="unlock-remember-hint"></small></span></label></div>
    <div class="unlock-buttons"><button id="unlock-submit" class="primary" type="submit"></button><button id="unlock-cancel" type="button"></button></div>
  </form>
</dialog>
<div id="unlock-toast" class="unlock-toast" role="status" hidden><div><strong id="unlock-toast-title"></strong><p id="unlock-toast-message"></p></div><button id="unlock-toast-close" type="button">×</button></div>`;

const element = <T extends HTMLElement = HTMLElement>(id: string) =>
  document.getElementById(id) as T;
const input = (id: string) => element<HTMLInputElement>(id);
const select = (id: string) => element<HTMLSelectElement>(id);
let invoke: Invoke | undefined;
let app: App | undefined;
let context: Data | undefined;
let status: Data = {};
let lastStatusKey = "";
let lastErrorCode: string | undefined;
let panelNoticeKind: "preview" | "browser" | undefined;
let savedDevices: Data[] = [];
let controlBusy = false;
let unlockBusy = false;
let unlockRequestId: string | undefined;
let unlockSessionId: string | undefined;
let unlockState: string | undefined;
let unlockErrorCode: string | undefined;
let unlockErrorFallback: "submit" | "cancel" | undefined;
let unlockToastTimer: ReturnType<typeof setTimeout> | undefined;
let disconnectedByUser = false;
let frameSize = "", frameRate = "";
let player: VideoPlayer | PreviewPlayer | undefined;
let usePreview = false;
let videoStarting = false, videoFailed = false, videoEpoch = 0;
let videoSession: string | undefined;
let videoGeneration: number | undefined;
const firstFrameRetryDelaysMs = [1000, 2000];
let videoRetryCount = 0, videoRetryAt = 0;
let imageAt = 0;
let busy = false,
  polling = false,
  started = false;
const audioPlayer = new AudioPlayer();
const humanInput = new HumanInput(element("screen"), element<HTMLTextAreaElement>("remote-input"),
  (args) => invoke!("input", args), showError);
function ownsInput() { return status.control_owner === "human" && status.human_view === context?.view_id; }

const invertWheel = element<HTMLButtonElement>("invert-wheel");
function text(id: string, value: string) {
  const el = element(id);
  if (el.textContent !== value) el.textContent = value;
}
function platformName(platform?: string) {
  return ({ macos: "macOS", windows: "Windows", linux: "Linux", android: "Android", ios: "iOS" } as Record<string, string>)[platform ?? ""] ?? t().remoteComputer;
}
function formatError(code: string): string {
  const s = t();
  return s.messages[code] ?? s.operationFailed(/^[A-Z_]+$/.test(code) ? code : "CONNECTION_ERROR");
}
function updatePasswordToggle() {
  const s = t();
  const visible = input("password").type === "text";
  text("password-toggle", visible ? s.hidePassword : s.showPassword);
  element("password-toggle").setAttribute("aria-label", visible ? s.hidePasswordAria : s.showPasswordAria);
  element("password-toggle").setAttribute("aria-pressed", String(visible));
}
function updateModeDescription() {
  const s = t();
  text("mode-description", select("mode").value === "control" ? s.modeHintControl : s.modeHintObserve);
}
function applyLanguage(lang: Language) {
  currentLanguage = lang;
  document.documentElement.lang = lang;
  select("language-select").value = lang;
  const s = t();
  text("brand-context", s.brandContext);
  select("language-select").setAttribute("aria-label", s.languageLabel);
  select("language-select").title = s.languageLabel;
  element("details-backdrop").setAttribute("aria-label", s.closeDetails);
  element("details-close").setAttribute("aria-label", s.closeDetails);
  text("details-label", root.classList.contains("details-open") ? s.detailsOpen : s.detailsClosed);
  element("connect-form").setAttribute("aria-label", s.connectFormAria);
  text("authorization-note", s.authorizationNote);
  text("device-label", s.deviceLabel);
  const newOpt = select("device").options[0];
  if (newOpt && newOpt.value === "") newOpt.textContent = s.connectNewDevice;
  text("device-id-label", s.deviceIdLabel);
  input("device-id").placeholder = s.deviceIdPlaceholder;
  text("password-label", s.passwordLabel);
  updatePasswordToggle();
  text("mode-label", s.modeLabel);
  text("mode-observe-option", s.modeObserve);
  text("mode-control-option", s.modeControl);
  updateModeDescription();
  text("preferences-summary", s.preferencesSummary);
  text("device-alias-label", s.deviceAliasLabel);
  text("device-alias-optional", s.optional);
  input("label").placeholder = s.deviceAliasPlaceholder;
  text("save-label", s.saveDevice);
  text("remember-label", s.rememberPassword);
  text("remember-hint", s.rememberPasswordHint);
  text("remember-unlock-label", s.rememberUnlock);
  text("remember-unlock-hint", s.rememberUnlockHint);
  text("authorize-label", s.authorizeFuture);
  text("authorize-hint", s.authorizeFutureHint);
  text("saved-unlock-label", s.systemUnlockPassword);
  text("advanced-summary", s.advancedSummary);
  text("server-label", s.serverLabel);
  text("port-label", s.portLabel);
  text("display-label", s.displayIndexLabel);
  text("privacy-note", s.privacyNote);
  text("session-device-id-dt", s.deviceIdLabel);
  text("session-access-dt", s.accessLabel);
  text("session-display-dt", s.displayLabel);
  text("session-agent-dt", s.agentStatusLabel);
  text("session-unlock-cred-dt", s.unlockPasswordLabel);
  text("session-unlock-status-dt", s.unlockStatusLabel);
  text("recovery-label", s.recoveryLabel);
  text("session-note", s.sessionNote);
  element("workspace").setAttribute("aria-label", s.workspaceAria);
  text("return-agent-label", s.returnAgent);
  text("invert-wheel-label", s.invertWheel);
  element("more-toggle").setAttribute("aria-label", s.sessionOptions);
  element("more-toggle").title = s.sessionOptions;
  text("attention-text", s.attentionUnlock);
  text("unlock-open", s.enterPassword);
  element("frame").setAttribute("aria-label", s.frameAria);
  element("remote-input").setAttribute("aria-label", s.remoteInputAria);
  text("stale", s.staleBanner);
  text("video-retry", s.videoRetry);
  text("video-browser", s.videoBrowser);
  element("session-menu").setAttribute("aria-label", s.sessionOptions);
  text("menu-caption", s.menuCaption);
  const focused = root.classList.contains("focus-mode");
  const focusLabel = focused ? s.focusRestore : s.focusExpand;
  text("focus-label", focusLabel);
  element("focus-view").setAttribute("aria-label", focusLabel);
  element("focus-view").title = focusLabel;
  text("volume-label", s.volumeLabel);
  text("disconnect-label", s.disconnect);
  text("menu-note", s.menuNote);
  text("unlock-title", s.unlockTitle);
  element("unlock-close").setAttribute("aria-label", s.unlockClose);
  text("unlock-password-label", s.systemUnlockPassword);
  text("unlock-remember-label", s.rememberUnlock);
  text("unlock-remember-hint", s.rememberUnlockHint);
  text("unlock-submit", s.unlockSubmit);
  text("unlock-cancel", s.unlockCancel);
  element("unlock-toast-close").setAttribute("aria-label", s.unlockToastClose);
  deviceChanged();
  if (lastErrorCode && !element("error").hidden) {
    text("error", formatError(lastErrorCode));
  }
  if (panelNoticeKind === "preview" && !element("panel-status").hidden) {
    text("panel-status", s.previewFallbackNotice);
  } else if (panelNoticeKind === "browser" && !element("panel-status").hidden) {
    text("panel-status", s.browserOpenedNotice);
  }
  if (videoFailed) {
    text("video-state", s.videoUnavailable);
    if (!imageAt) {
      text("empty-title", s.emptyVideoFailedTitle);
      text("empty-description", s.emptyVideoFailedDesc);
    }
  } else if (videoRetryCount) {
    renderVideoRecovery();
  } else if (imageAt) {
    text("video-state", usePreview ? s.videoPreview : s.videoLive);
  }
  renderStatus(status);
}

select("language-select").onchange = () => {
  const next = select("language-select").value;
  if (!isLanguage(next)) return;
  userSelectedLanguage = true;
  try { localStorage.setItem(STORAGE_LANG_KEY, next); } catch { /* ignore */ }
  applyLanguage(next);
  if (invoke && context?.view_id) {
    void invoke("language", { language: next }).catch(() => {});
  }
};

function resetMetrics() {
  humanInput.setFrame(undefined);
  imageAt = 0;
  frameSize = frameRate = "";
  text("resolution", "—");
  text("fps", "—");
  element<HTMLButtonElement>("focus-view").disabled = true;
}
function setFocus(focused: boolean) {
  const s = t();
  root.classList.toggle("focus-mode", focused);
  const button = element<HTMLButtonElement>("focus-view");
  const label = focused ? s.focusRestore : s.focusExpand;
  text("focus-label", label);
  if (focused) setDetails(false);
  button.setAttribute("aria-pressed", String(focused));
  button.setAttribute("aria-label", label);
  button.title = label;
}
function setDetails(open: boolean) {
  const wasOpen = root.classList.contains("details-open");
  if (wasOpen === open) return;
  const restoreFocus = !open && wasOpen &&
    element("sidebar").contains(document.activeElement);
  root.classList.toggle("details-open", open);
  element("details-backdrop").hidden = !open;
  element("details-toggle").setAttribute("aria-expanded", String(open));
  text("details-label", open ? t().detailsOpen : t().detailsClosed);
  if (open) { setSessionMenu(false, false); element("details-close").focus(); }
  else if (restoreFocus && !root.classList.contains("focus-mode")) element("details-toggle").focus();
}
function positionSessionMenu() {
  const menu = element("session-menu");
  const rect = element("more-toggle").getBoundingClientRect();
  menu.style.top = `${Math.max(8, Math.min(rect.bottom + 6, window.innerHeight - menu.offsetHeight - 8))}px`;
  menu.style.right = `${Math.max(8, window.innerWidth - rect.right)}px`;
}
function setSessionMenu(open: boolean, restoreFocus = true) {
  const menu = element("session-menu");
  if (!menu.hidden === open) return;
  const hadFocus = menu.contains(document.activeElement);
  menu.hidden = !open;
  element("more-toggle").setAttribute("aria-expanded", String(open));
  if (open) {
    setDetails(false);
    positionSessionMenu();
    menu.querySelector<HTMLButtonElement>("button:not(:disabled):not([hidden])")?.focus();
  } else if (restoreFocus && hadFocus) element("more-toggle").focus();
}
element("details-toggle").onclick = () => setDetails(!root.classList.contains("details-open"));
element("details-close").onclick = element("details-backdrop").onclick = () => setDetails(false);
element("more-toggle").onclick = () => setSessionMenu(element("session-menu").hidden);
element("focus-view").onclick = () => {
  setSessionMenu(false);
  setFocus(!root.classList.contains("focus-mode"));
};
document.addEventListener("pointerdown", (event) => {
  if (!element("session-menu").hidden && event.target instanceof Node &&
      !element("session-menu").contains(event.target) && !element("more-toggle").contains(event.target))
    setSessionMenu(false, false);
});
document.addEventListener("focusin", (event) => {
  if (!element("session-menu").hidden && event.target instanceof Node &&
      !element("session-menu").contains(event.target) && !element("more-toggle").contains(event.target))
    setSessionMenu(false, false);
});
window.addEventListener("resize", () => { if (!element("session-menu").hidden) positionSessionMenu(); });
window.addEventListener("keydown", (event) => {
  if (event.key !== "Escape" || element<HTMLDialogElement>("unlock-dialog").open) return;
  if (!element("session-menu").hidden) { event.preventDefault(); setSessionMenu(false); }
  else if (root.classList.contains("details-open")) { event.preventDefault(); setDetails(false); }
  else if (!ownsInput() && root.classList.contains("focus-mode")) setFocus(false);
});
function hidePassword() {
  input("password").type = "password";
  updatePasswordToggle();
}
element("password-toggle").onclick = () => {
  if (input("password").type === "text") return hidePassword();
  input("password").type = "text";
  updatePasswordToggle();
};
select("mode").onchange = updateModeDescription;
function showError(error: unknown) {
  const code = error instanceof Error ? error.message : "INTERNAL_ERROR";
  lastErrorCode = code;
  element("error").textContent = formatError(code);
  element("error").hidden = false;
}
function clearError() {
  lastErrorCode = undefined;
  element("error").hidden = true;
}
function check(result: Data): Data {
  if (result.error) {
    const error = typeof result.error === "string"
      ? { code: "CONNECTION_FAILED", reason: result.error } : result.error;
    throw new Error(Object.hasOwn(t().messages, error.reason)
      ? error.reason : error.code ?? "INTERNAL_ERROR");
  }
  return result;
}
async function devices() {
  const result = await invoke!("devices");
  if (!started && result.defaults) {
    input("server").value = result.defaults.server;
    input("port").value = String(result.defaults.port);
    if (!userSelectedLanguage && isLanguage(result.defaults.language) && result.defaults.language !== currentLanguage) {
      try { localStorage.setItem(STORAGE_LANG_KEY, result.defaults.language); } catch { /* ignore */ }
      applyLanguage(result.defaults.language);
    }
  }
  const chosen = select("device").value || context?.device_alias || "";
  select("device").replaceChildren(new Option(t().connectNewDevice, ""));
  savedDevices = result.devices ?? [];
  for (const d of savedDevices)
    select("device").add(
      new Option(`${d.device_alias} · ${d.device_id}`, d.device_alias),
    );
  select("device").value = [...select("device").options].some(
    (o) => o.value === chosen,
  )
    ? chosen
    : "";
  deviceChanged();
}
function deviceChanged() {
  const saved = !!select("device").value;
  element("new-device").hidden = saved;
  element("new-device-label").hidden = saved;
  input("server").disabled = input("port").disabled = saved;
  input("password").placeholder = saved
    ? t().passwordPlaceholderSaved
    : t().passwordPlaceholderNew;
}
select("device").onchange = deviceChanged;
input("save").onchange = () => {
  for (const name of ["remember", "remember-unlock", "authorize"]) {
    input(name).disabled = !input("save").checked;
    if (!input("save").checked) input(name).checked = false;
  }
  savedUnlockChanged();
};
function savedUnlockChanged() {
  element("saved-unlock-field").hidden = !input("remember-unlock").checked;
  if (!input("remember-unlock").checked) input("saved-unlock-password").value = "";
}
input("remember-unlock").onchange = savedUnlockChanged;
function hideUnlockToast() {
  clearTimeout(unlockToastTimer);
  unlockToastTimer = undefined;
  element("unlock-toast").hidden = true;
}
function openUnlockDialog() {
  const dialog = element<HTMLDialogElement>("unlock-dialog");
  if (status.unlock?.state !== "awaiting_password" || dialog.open) return;
  hideUnlockToast();
  dialog.showModal();
}
element("unlock-open").onclick = openUnlockDialog;
element("unlock-close").onclick = () => element<HTMLDialogElement>("unlock-dialog").close();
element<HTMLDialogElement>("unlock-dialog").onclose = () => {
  if (element<HTMLDialogElement>("unlock-dialog").open) return;
  input("unlock-password").value = "";
  input("unlock-remember").checked = false;
};
element("unlock-toast-close").onclick = hideUnlockToast;
function renderUnlock(s: Data) {
  const tr = t();
  const request = s.unlock;
  const pending = request?.state === "awaiting_password";
  const visible = !!request && ["ready", "waiting_frame"].includes(s.state);
  const sessionChanged = s.session_id !== unlockSessionId;
  const changed = sessionChanged || request?.request_id !== unlockRequestId;
  const stateChanged = changed || request?.state !== unlockState;
  const finished = ["submitted", "verified", "cancelled", "failed"].includes(request?.state);
  const dialog = element<HTMLDialogElement>("unlock-dialog");
  if (changed || !pending || !visible) {
    input("unlock-password").value = "";
    input("unlock-remember").checked = false;
  }
  if (changed || finished) {
    unlockErrorCode = undefined;
    unlockErrorFallback = undefined;
  }
  if (changed || !visible) hideUnlockToast();
  if (dialog.open && (changed || !visible || finished)) dialog.close();
  unlockRequestId = request?.request_id;
  unlockSessionId = s.session_id;
  unlockState = request?.state;
  const device = savedDevices.find((d) => d.device_alias === s.device_alias);
  if (request?.credential_saved && device) device.unlock_credential_provider = "keyring";
  const provider = request?.credential_saved ? "keyring" : device?.unlock_credential_provider;
  text("session-unlock-credential", provider === "keyring" ? tr.unlockCredSaved
    : provider === "environment" ? tr.unlockCredEnv : tr.unlockCredNone);
  element("session-unlock-row").hidden = !visible;
  text("session-unlock-state", tr.unlockStates[request?.state] ?? "—");
  element("session-unlock-state").dataset.state = request?.state ?? "";
  element("unlock-open").hidden = !visible || !pending;
  element("attention").hidden = !visible || !pending;
  element<HTMLButtonElement>("unlock-open").disabled = unlockBusy;
  element("unlock-form").hidden = !pending;
  input("unlock-password").disabled = unlockBusy;
  input("unlock-remember").disabled = unlockBusy || !device;
  element<HTMLButtonElement>("unlock-submit").disabled = unlockBusy;
  element<HTMLButtonElement>("unlock-cancel").disabled = unlockBusy;
  const unlockErrorText = unlockErrorCode
    ? tr.messages[unlockErrorCode] ?? (unlockErrorFallback === "cancel" ? tr.unlockCancelError : tr.unlockSubmitError)
    : unlockErrorFallback === "cancel" ? tr.unlockCancelError
    : unlockErrorFallback === "submit" ? tr.unlockSubmitError : "";
  text("unlock-status", unlockErrorText || (unlockBusy || request?.state === "submitting"
    ? tr.unlockSubmitting : tr.unlockPrompt));
  if (visible && pending && stateChanged) openUnlockDialog();
  if (visible && finished) {
    text("unlock-toast-title", request.state === "verified" ? tr.unlockToastVerified
      : request.state === "submitted" ? tr.unlockToastSubmitted
      : request.state === "cancelled" ? tr.unlockToastCancelled : tr.unlockToastFailed);
    let message = ["submitted", "verified"].includes(request.state) ? tr.unlockToastContinuing : "";
    if (request.credential_saved) message = tr.unlockToastSaved;
    if (request.error) message = tr.messages[request.error.code] ?? tr.unlockToastCheckScreen;
    if (request.persistence_error) message = request.persistence_error === "UNLOCK_NOT_CONFIRMED"
      ? tr.unlockToastNotConfirmed : tr.unlockToastSaveFailed;
    text("unlock-toast-message", message);
    element("unlock-toast-message").hidden = !message;
    element("unlock-toast").dataset.state = request.state;
    if (stateChanged && !sessionChanged) {
      element("unlock-toast").hidden = false;
      clearTimeout(unlockToastTimer);
      unlockToastTimer = setTimeout(hideUnlockToast, 6000);
    }
  }
}
element<HTMLFormElement>("unlock-form").onsubmit = async (event) => {
  event.preventDefault();
  if (unlockBusy || !unlockRequestId || !invoke) return;
  const args: Data = { request_id: unlockRequestId, password: input("unlock-password").value,
    remember_password: input("unlock-remember").checked };
  input("unlock-password").value = "";
  unlockErrorCode = undefined;
  unlockErrorFallback = undefined;
  unlockBusy = true;
  renderUnlock(status);
  try {
    const result = await invoke("unlock", args);
    renderStatus({ ...status, unlock: result.unlock });
    await devices();
  } catch (error) {
    unlockErrorCode = error instanceof Error ? error.message : "";
    unlockErrorFallback = "submit";
  }
  finally { args.password = undefined; unlockBusy = false; renderUnlock(status); }
};
element("unlock-cancel").onclick = async () => {
  if (!unlockRequestId || unlockBusy || !invoke) return;
  input("unlock-password").value = "";
  try {
    const result = await invoke("unlock", { request_id: unlockRequestId, cancel: true });
    renderStatus({ ...status, unlock: result.unlock });
  } catch (error) {
    unlockErrorCode = error instanceof Error ? error.message : "";
    unlockErrorFallback = "cancel";
    renderUnlock(status);
  }
};
function renderStatus(s: Data) {
  const tr = t();
  const connected = s.state === "ready" || s.state === "waiting_frame";
  const hasSession = connected || s.state === "reconnecting";
  const lost = ["closed", "failed"].includes(s.state);
  if (lost && !disconnectedByUser && ["ready", "waiting_frame"].includes(status.state)) showError(new Error("CONNECTION_LOST"));
  const changedSession = s.session_id !== status.session_id;
  status = s;
  element<HTMLButtonElement>("audio-play").disabled = !connected || usePreview;
  input("audio-volume").disabled = !connected || usePreview;
  const audioLabel = audioPlayer.enabled ? tr.audioMute : tr.audioPlay;
  text("audio-label", audioLabel);
  element("audio-play").setAttribute("aria-label", audioLabel);
  element("audio-play").setAttribute("aria-pressed", String(audioPlayer.enabled));
  element("audio-play").title = audioLabel;
  if (!connected || changedSession) audioPlayer.flush();
  humanInput.update(connected && ownsInput() ? s.human_input_epoch : undefined);
  humanInput.invertWheel = s.invert_wheel === true;
  invertWheel.hidden = !connected || !ownsInput();
  invertWheel.setAttribute("aria-pressed", String(humanInput.invertWheel));
  text("take-over-label", ownsInput() ? tr.returnAgent : tr.takeOver);
  element("take-over").setAttribute("aria-pressed", String(ownsInput()));
  element<HTMLButtonElement>("take-over").disabled = !connected || !s.control_allowed ||
    s.viewer_input_protocol !== "events/1" || controlBusy || (!imageAt && !ownsInput());
  element("take-over").hidden = !s.control_allowed || ownsInput();
  element("return-agent").hidden = !connected || !ownsInput();
  element<HTMLButtonElement>("return-agent").disabled = element<HTMLButtonElement>("take-over").disabled;
  renderUnlock(s);
  const connecting = busy || s.state === "waiting_frame" || s.state === "reconnecting";
  root.dataset.session = String(hasSession);
  root.dataset.connected = String(connected);
  root.dataset.connecting = String(connecting);
  root.dataset.controlling = String(connected && s.control === true && s.control_allowed === true && !s.human_paused);
  element("connection").dataset.state = connected ? "online" : connecting ? "connecting" : lost && !disconnectedByUser ? "offline" : "idle";
  text("connection-label", connected ? tr.connConnected : connecting ? tr.connConnecting : lost ? tr.connDisconnected : tr.connIdle);
  element("connect-form").hidden = connected || s.state === "reconnecting";
  element("session-card").hidden = !connected && s.state !== "reconnecting";
  text("sidebar-title", hasSession ? tr.sidebarSessionTitle : tr.sidebarAuthTitle);
  text("device-name", hasSession ? s.device_alias || tr.remoteComputer : tr.remoteScreen);
  if (!hasSession || changedSession) { setDetails(false); setSessionMenu(false, false); }
  // Native control state describes permissions/ownership, not task execution.
  const agentState = s.state === "reconnecting" ? "recovering" : !connected ? "idle"
    : s.control_owner === "human" ? "human" : s.human_paused ? "paused"
    : s.unlock?.state === "awaiting_password" ? "unlock"
    : !s.control_allowed ? "observe" : s.control ? "enabled" : "idle";
  const agentLabel = s.state === "reconnecting" ? tr.agentRecovering : !connected ? tr.agentWaitingAuth
    : agentState === "human" ? ownsInput() ? tr.agentHumanOwn : tr.agentHumanOther
    : agentState === "paused" ? tr.agentPaused : agentState === "unlock" ? tr.agentUnlock
    : agentState === "observe" ? tr.agentObserve : agentState === "enabled" ? tr.agentEnabled : tr.agentDisabled;
  text("agent-state", agentLabel);
  element("agent-state").dataset.state = agentState;
  const platform = platformName(s.platform);
  text("session-info", connected ? `${platform} · ${tr.displayNumber((s.display ?? 0) + 1)}` : tr.sessionWaiting);
  text("session-device", s.device_alias || tr.remoteComputer);
  text("session-platform", platform);
  const device = savedDevices.find((d) => d.device_alias === s.device_alias);
  element("session-device-id-row").hidden = !device;
  text("session-device-id", device ? String(device.device_id).replace(/(\d{3})(?=\d)/g, "$1 ") : "");
  text("session-access", s.control_allowed ? tr.accessControl : tr.accessObserve);
  text("session-display", tr.displayNumber((s.display ?? 0) + 1));
  text("session-agent", agentLabel);
  input("recovery").checked = s.reconnect_enabled === true;
  input("recovery").disabled = !s.session_id;
  element("session-agent").dataset.paused = String(!!s.human_paused);
  element<HTMLButtonElement>("pause").disabled = !connected || !s.control_allowed || controlBusy || s.control_owner === "human";
  element("pause").hidden = !connected || !s.control_allowed || s.control_owner === "human";
  element("pause").classList.toggle("soft", !!s.human_paused);
  const pauseLabel = s.human_paused ? tr.resumeAgent : tr.pauseAgent;
  text("pause-label", pauseLabel);
  element("pause").title = s.human_paused ? tr.resumeAgentTitle : tr.pauseAgentTitle;
  element<HTMLButtonElement>("disconnect").disabled = !s.session_id || controlBusy || busy;
  element<HTMLButtonElement>("connect").disabled = busy || connected || !invoke;
  element<HTMLFieldSetElement>("connection-fields").disabled = busy;
  element("connect").setAttribute("aria-busy", String(busy));
  text("connect-label", busy ? tr.connectingButton : tr.connectButton);
  if (!connected) {
    element("frame").hidden = true;
    element("empty").hidden = false;
    element("stale").hidden = true;
    resetMetrics();
    if (root.classList.contains("focus-mode")) setFocus(false);
  } else if (changedSession) {
    resetMetrics();
    element("frame").hidden = true;
    element("empty").hidden = false;
  }
  if (!imageAt && !videoFailed && !videoRetryCount) {
    text("empty-title", connecting || connected ? tr.emptyConnectingTitle : lost ? tr.emptyEndedTitle : tr.emptyNotConnectedTitle);
    text("empty-description", connecting || connected ? tr.emptyConnectingDesc : lost ? tr.emptyEndedDesc : tr.emptyNotConnectedDesc);
    text("video-state", connecting || connected ? tr.videoWaiting : tr.videoIdle);
    element("video-state").dataset.state = "idle";
  }
}
async function connect() {
  if (!invoke || busy || ["ready", "waiting_frame"].includes(status.state)) return;
  const saved = select("device").value;
  const cleanId = input("device-id").value.replace(/\s/g, "");
  if (!saved && !/^\d{9}$/.test(cleanId)) {
    showError(new Error("DEVICE_ID_REQUIRED"));
    input("device-id").focus();
    return;
  }
  clearError();
  disconnectedByUser = false;
  busy = true;
  renderStatus(status);
  let args: Data = {
    mode: select("mode").value,
    display_index: Number(input("display").value),
    save_device: input("save").checked,
    remember_password: input("remember").checked,
    remember_unlock_password: input("remember-unlock").checked,
    persistent_authorization: input("authorize").checked,
    ...(saved
      ? { device_alias: saved }
      : {
          device_id: cleanId,
          server: input("server").value,
          port: Number(input("port").value),
          ...(input("label").value ? { label: input("label").value } : {}),
        }),
  };
  if (!saved || input("password").value)
    args.password = input("password").value;
  if (input("remember-unlock").checked) args.unlock_password = input("saved-unlock-password").value;
  input("password").value = "";
  input("saved-unlock-password").value = "";
  hidePassword();
  try {
    const result = await invoke("connect", args);
    args = {};
    lastStatusKey = "";
    renderStatus(result);
    if (result.persistence_error)
      showError(new Error(result.persistence_error));
    await devices();
  } catch (error) {
    args = {};
    showError(error);
  } finally {
    busy = false;
    renderStatus(status);
  }
}
element("connect").onclick = () => {
  void connect();
};
element("connect-form").addEventListener("keydown", (event) => {
  if (event.key === "Enter" && event.target instanceof HTMLInputElement) {
    event.preventDefault();
    void connect();
  }
});
input("recovery").onchange = async () => {
  if (!invoke) return;
  input("recovery").disabled = true;
  try {
    await invoke("recovery", { enabled: input("recovery").checked });
    lastStatusKey = "";
    renderStatus(await invoke("status"));
  } catch (error) { showError(error); renderStatus(status); }
};
element("audio-play").onclick = async () => {
  if (!invoke) return;
  const enabled = !audioPlayer.enabled;
  element<HTMLButtonElement>("audio-play").disabled = true;
  try {
    await audioPlayer.enable(enabled);
    audioPlayer.volume(Number(input("audio-volume").value));
    await invoke("audio", { enabled });
  } catch (error) { await audioPlayer.enable(false); showError(error); }
  finally { renderStatus(status); }
};
input("audio-volume").oninput = () => audioPlayer.volume(Number(input("audio-volume").value));
invertWheel.onclick = async () => {
  if (!invoke || !ownsInput() || invertWheel.disabled) return;
  const session_id = status.session_id;
  invertWheel.disabled = true;
  try {
    const result = await invoke("wheel", { session_id, inverted: !humanInput.invertWheel });
    if (session_id === status.session_id) renderStatus({ ...status, invert_wheel: result.invert_wheel });
  } catch (error) { showError(error); }
  finally { invertWheel.disabled = false; }
};
element("take-over").onclick = element("return-agent").onclick = async () => {
  if (controlBusy || !invoke) return;
  setSessionMenu(false);
  controlBusy = true;
  humanInput.release();
  renderStatus(status);
  try {
    await invoke("control", { operation: ownsInput() ? "resume" : "take_over" });
    lastStatusKey = "";
    renderStatus(await invoke("status"));
  } catch (error) { showError(error); }
  finally { controlBusy = false; renderStatus(status); }
};
element("pause").onclick = async () => {
  if (controlBusy || !invoke) return;
  controlBusy = true;
  renderStatus(status);
  try {
    await invoke("control", {
      operation: status.human_paused ? "resume" : "pause",
    });
    lastStatusKey = "";
    renderStatus(await invoke("status"));
  } catch (e) {
    showError(e);
  } finally {
    controlBusy = false;
    renderStatus(status);
  }
};
element("disconnect").onclick = async () => {
  if (controlBusy || !invoke) return;
  setSessionMenu(false);
  controlBusy = true;
  disconnectedByUser = true;
  renderStatus(status);
  try {
    await closePreview();
    await invoke("control", { operation: "disconnect" });
    clearError();
    resetMetrics();
    lastStatusKey = "";
    renderStatus(await invoke("status"));
  } catch (e) {
    disconnectedByUser = false;
    showError(e);
  } finally {
    controlBusy = false;
    renderStatus(status);
  }
};
async function closePreview() {
  audioPlayer.flush();
  ++videoEpoch;
  player?.stop();
  player = undefined;
  videoSession = undefined;
  videoGeneration = undefined;
  videoStarting = videoFailed = false;
  panelNoticeKind = undefined;
  videoRetryCount = videoRetryAt = 0;
  element("video-retry").hidden = true;
  element("video-browser").hidden = true;
  element("panel-status").hidden = true;
}
function renderVideoRecovery() {
  const strings = t();
  text("video-state", strings.videoRecovering);
  element("video-state").dataset.state = "stale";
  text("empty-title", strings.emptyVideoRecoveringTitle);
  text("empty-description", strings.emptyVideoRecoveringDesc(videoRetryCount, firstFrameRetryDelaysMs.length));
}
async function startPreview() {
  if (player || videoStarting || videoFailed || document.hidden || !invoke ||
      status.state !== "ready" || performance.now() < videoRetryAt) return;
  const epoch = ++videoEpoch;
  videoSession = status.session_id;
  videoGeneration = status.generation;
  videoStarting = true;
  const failed = (error: Error) => {
    if (epoch !== videoEpoch) return;
    if (!CROSSDESK_APPS && error.message === "VIDEO_FIRST_FRAME_TIMEOUT") {
      const delay = firstFrameRetryDelaysMs[videoRetryCount];
      if (delay !== undefined) {
        // The timed-out player has stopped. The next eligible status poll
        // obtains a fresh grant after checking the session and generation.
        player = undefined;
        audioPlayer.flush();
        videoRetryAt = performance.now() + delay;
        ++videoRetryCount;
        element("video-retry").hidden = false;
        renderVideoRecovery();
        return;
      }
    }
    if (CROSSDESK_APPS && !usePreview &&
        ["VIDEO_POLICY_BLOCKED", "VIDEO_UNAVAILABLE", "VIDEO_FIRST_FRAME_TIMEOUT", "VIDEO_UNSUPPORTED"].includes(error.message)) {
      player?.stop();
      player = undefined;
      usePreview = true;
      videoStarting = false;
      void startPreview();
      return;
    }
    videoFailed = true;
    showError(error);
    element("video-retry").hidden = false;
    element("video-browser").hidden = !CROSSDESK_APPS;
    element("stale").hidden = !imageAt;
    text("video-state", t().videoUnavailable);
    element("video-state").dataset.state = "stale";
    if (!imageAt) {
      text("empty-title", t().emptyVideoFailedTitle);
      text("empty-description", t().emptyVideoFailedDesc);
    }
  };
  const presented = (info: FrameInfo) => {
    if (epoch !== videoEpoch) return;
    if (videoRetryCount) {
      videoRetryCount = videoRetryAt = 0;
      element("video-retry").hidden = true;
    }
    humanInput.setFrame({ ...info, ...(info.sourceSize ?? {}) });
    imageAt = Date.now();
    element("frame").hidden = false;
    element("empty").hidden = true;
    element("stale").hidden = true;
    const size = `${info.width} × ${info.height}`;
    const rate = info.fps > 0 ? `${info.fps.toFixed(1)} FPS` : t().fpsMeasuring;
    if (size !== frameSize) { frameSize = size; text("resolution", size); }
    if (rate !== frameRate) { frameRate = rate; text("fps", rate); }
    element<HTMLButtonElement>("focus-view").disabled = false;
    text("video-state", usePreview ? t().videoPreview : t().videoLive);
    element("video-state").dataset.state = "live";
  };
  try {
    if (usePreview) {
      audioPlayer.flush();
      element<HTMLButtonElement>("audio-play").disabled = true;
      input("audio-volume").disabled = true;
      clearError();
      panelNoticeKind = "preview";
      text("panel-status", t().previewFallbackNotice);
      element("panel-status").hidden = false;
      const preview = new PreviewPlayer(element<HTMLCanvasElement>("frame"), status.generation,
        (args) => invoke!("preview", args), presented, failed);
      player = preview;
      preview.start();
      return;
    }
    const grant = await invoke("video_open");
    if (epoch !== videoEpoch || document.hidden) return;
    const video = new VideoPlayer(element<HTMLCanvasElement>("frame"), presented,
      failed, element<HTMLCanvasElement>("agent-cursor"), (bytes) => audioPlayer.accept(bytes));
    player = video;
    video.start(grant.url, grant.ticket, grant.protocol, grant.decoder);
  } catch (error) {
    failed(error instanceof Error ? error : new Error("VIDEO_UNAVAILABLE"));
  } finally {
    if (epoch === videoEpoch) videoStarting = false;
  }
}
element("video-retry").onclick = async () => {
  await closePreview();
  usePreview = false;
  clearError();
  await startPreview();
};
element("video-browser").onclick = async () => {
  try {
    const result = await app!.callServerTool({name: "crossdesk_open_browser", arguments: {view_id: context!.view_id}});
    if (result.isError) throw new Error("VIDEO_UNAVAILABLE");
    started = false;
    await closePreview();
    clearError();
    for (const name of ["connect", "pause", "disconnect"])
      element<HTMLButtonElement>(name).disabled = true;
    panelNoticeKind = "browser";
    element("panel-status").hidden = false;
    element("panel-status").textContent = t().browserOpenedNotice;
  } catch (error) { showError(error); }
};
async function poll() {
  if (polling || !invoke || !started || document.hidden || busy || controlBusy) return;
  polling = true;
  try {
    const epoch = videoEpoch;
    const next = await invoke("status");
    if (epoch !== videoEpoch) return;
    const nextKey = JSON.stringify(next);
    if (nextKey !== lastStatusKey) {
      lastStatusKey = nextKey;
      renderStatus(next);
    }
    if (videoSession && (videoSession !== status.session_id ||
        videoGeneration !== status.generation)) {
      if (videoFailed) clearError();
      await closePreview();
    }
    if (status.state !== "ready" || document.hidden) {
      if (player || videoStarting || videoFailed) await closePreview();
      return;
    }
    await startPreview();
    const stale = !!imageAt && Date.now() - imageAt > 2000;
    element("stale").hidden = !stale;
    if (stale) {
      if (!videoRetryCount && !videoFailed) text("video-state", t().videoWaiting);
      element("video-state").dataset.state = "stale";
      text("fps", "—");
      frameRate = "";
    }
  } catch (error) { showError(error); }
  finally { polling = false; }
}
document.addEventListener("visibilitychange", () => {
  if (document.hidden) void closePreview();
  else void poll();
});
window.addEventListener("pagehide", () => {
  element<HTMLDialogElement>("unlock-dialog").close();
  hideUnlockToast();
  input("unlock-password").value = "";
  input("saved-unlock-password").value = "";
  void closePreview();
});
setInterval(() => {
  void poll();
}, 1000);
async function ready(next: Data) {
  if (
    started &&
    context?.view_id === next.view_id &&
    context?.view_generation === next.view_generation
  )
    return;
  if (started) await closePreview();
  context = next;
  lastStatusKey = "";
  panelNoticeKind = undefined;
  element("panel-status").hidden = true;
  started = false;
  await invoke!("ready");
  await devices();
  started = true;
  element<HTMLButtonElement>("connect").disabled = false;
  await poll();
}
async function start() {
  applyLanguage(currentLanguage);
  if (CROSSDESK_APPS) {
    const { App } = await import("@modelcontextprotocol/ext-apps");
    app = new App({ name: "CrossDesk MCP", version: CROSSDESK_MCP_VERSION }, {});
    const names: Record<string, string> = {
      ready: "crossdesk_ui_ready",
      devices: "crossdesk_ui_list_devices",
      status: "crossdesk_ui_get_session",
      connect: "crossdesk_ui_connect",
      video_open: "crossdesk_video_open",
      preview: "crossdesk_ui_preview",
      control: "crossdesk_viewer_control",
      unlock: "crossdesk_ui_unlock",
      recovery: "crossdesk_ui_recovery",
      input: "crossdesk_ui_input",
      wheel: "crossdesk_ui_wheel",
      audio: "crossdesk_ui_audio",
      language: "crossdesk_ui_language",
    };
    let connected = false,
      initial: Data | undefined;
    invoke = async (name, args = {}) => {
      const result = await app!.callServerTool({
        name: names[name]!,
        arguments: {
          ...args,
          view_id: context!.view_id,
          view_generation: context!.view_generation,
          ui_token: context!.ui_token,
        },
      });
      const data =
        result.structuredContent ??
        JSON.parse((result.content?.[0] as Data)?.text ?? "{}");
      check(data);
      return name === "preview" ? (result._meta?.["crossdesk/preview"] as Data) ?? data : data;
    };
    app.ontoolresult = (result) => {
      const meta = result._meta?.["crossdesk/ui"] as Data | undefined;
      if (!meta) return;
      initial = { ...(result.structuredContent ?? {}), ...meta };
      if (connected) void ready(initial).catch(showError);
    };
    app.onteardown = async () => {
      await closePreview();
      return {};
    };
    await app.connect();
    connected = true;
    if (initial) await ready(initial);
  } else {
    let csrf = "";
    const request = async (path: string, body?: Data) =>
      check(
        await (
          await fetch("/api/" + path, {
            method: body ? "POST" : "GET",
            credentials: "same-origin",
            headers: body
              ? { "Content-Type": "application/json", "X-CrossDesk-CSRF": csrf }
              : {},
            body: body ? JSON.stringify(body) : undefined,
            cache: "no-store",
          })
        ).json(),
      );
    const bootstrap = new URLSearchParams(location.hash.slice(1)).get(
      "bootstrap",
    );
    history.replaceState(null, "", location.pathname);
    const result = bootstrap
      ? await request("bootstrap", { token: bootstrap })
      : await request("context");
    csrf = result.csrf;
    invoke = (name, args = {}) =>
      request(name, { ...args, view_id: context!.view_id });
    const previous = sessionStorage.getItem("crossdesk-view");
    const selected = bootstrap ? result : result.views.find((view: Data) => view.view_id === previous) ?? result.views.at(-1);
    await ready(selected);
    sessionStorage.setItem("crossdesk-view", selected.view_id);
  }
}
void start().catch(showError);
