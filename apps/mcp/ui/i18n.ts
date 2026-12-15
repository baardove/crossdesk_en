export type Language = "en" | "nb" | "zh-CN";

export const DEFAULT_LANGUAGE: Language = "en";

export const LANGUAGE_OPTIONS: ReadonlyArray<{ code: Language; label: string }> = [
  { code: "en", label: "English" },
  { code: "nb", label: "Norsk" },
  { code: "zh-CN", label: "简体中文" },
];

export function isLanguage(value: unknown): value is Language {
  return value === "en" || value === "nb" || value === "zh-CN";
}

export interface Strings {
  brandContext: string;
  languageLabel: string;
  detailsOpen: string;
  detailsClosed: string;
  closeDetails: string;
  connConnected: string;
  connConnecting: string;
  connDisconnected: string;
  connIdle: string;
  sidebarAuthTitle: string;
  sidebarSessionTitle: string;
  connectFormAria: string;
  authorizationNote: string;
  deviceLabel: string;
  connectNewDevice: string;
  deviceIdLabel: string;
  deviceIdPlaceholder: string;
  passwordLabel: string;
  passwordPlaceholderNew: string;
  passwordPlaceholderSaved: string;
  showPassword: string;
  showPasswordAria: string;
  hidePassword: string;
  hidePasswordAria: string;
  modeLabel: string;
  modeObserve: string;
  modeControl: string;
  modeHintObserve: string;
  modeHintControl: string;
  preferencesSummary: string;
  deviceAliasLabel: string;
  optional: string;
  deviceAliasPlaceholder: string;
  saveDevice: string;
  rememberPassword: string;
  rememberPasswordHint: string;
  rememberUnlock: string;
  rememberUnlockHint: string;
  authorizeFuture: string;
  authorizeFutureHint: string;
  systemUnlockPassword: string;
  advancedSummary: string;
  serverLabel: string;
  portLabel: string;
  displayIndexLabel: string;
  connectButton: string;
  connectingButton: string;
  privacyNote: string;
  remoteComputer: string;
  accessLabel: string;
  accessControl: string;
  accessObserve: string;
  displayLabel: string;
  displayNumber: (n: number) => string;
  agentStatusLabel: string;
  unlockPasswordLabel: string;
  unlockCredSaved: string;
  unlockCredEnv: string;
  unlockCredNone: string;
  unlockStatusLabel: string;
  recoveryLabel: string;
  sessionNote: string;
  workspaceAria: string;
  remoteScreen: string;
  returnAgent: string;
  pauseAgent: string;
  pauseAgentTitle: string;
  resumeAgent: string;
  resumeAgentTitle: string;
  sessionOptions: string;
  attentionUnlock: string;
  enterPassword: string;
  frameAria: string;
  remoteInputAria: string;
  staleBanner: string;
  videoIdle: string;
  videoWaiting: string;
  videoRecovering: string;
  emptyVideoRecoveringTitle: string;
  emptyVideoRecoveringDesc: (attempt: number, limit: number) => string;
  videoUnavailable: string;
  videoPreview: string;
  videoLive: string;
  fpsMeasuring: string;
  sessionWaiting: string;
  videoRetry: string;
  videoBrowser: string;
  emptyNotConnectedTitle: string;
  emptyNotConnectedDesc: string;
  emptyConnectingTitle: string;
  emptyConnectingDesc: string;
  emptyEndedTitle: string;
  emptyEndedDesc: string;
  emptyVideoFailedTitle: string;
  emptyVideoFailedDesc: string;
  previewFallbackNotice: string;
  browserOpenedNotice: string;
  menuCaption: string;
  focusExpand: string;
  focusRestore: string;
  takeOver: string;
  invertWheel: string;
  audioPlay: string;
  audioMute: string;
  volumeLabel: string;
  disconnect: string;
  menuNote: string;
  agentRecovering: string;
  agentWaitingAuth: string;
  agentHumanOwn: string;
  agentHumanOther: string;
  agentPaused: string;
  agentUnlock: string;
  agentObserve: string;
  agentEnabled: string;
  agentDisabled: string;
  unlockTitle: string;
  unlockClose: string;
  unlockSubmit: string;
  unlockCancel: string;
  unlockToastClose: string;
  unlockPrompt: string;
  unlockSubmitting: string;
  unlockStates: Record<string, string>;
  unlockToastVerified: string;
  unlockToastSubmitted: string;
  unlockToastCancelled: string;
  unlockToastFailed: string;
  unlockToastContinuing: string;
  unlockToastSaved: string;
  unlockToastCheckScreen: string;
  unlockToastNotConfirmed: string;
  unlockToastSaveFailed: string;
  unlockSubmitError: string;
  unlockCancelError: string;
  operationFailed: (code: string) => string;
  messages: Record<string, string>;
}

const en: Strings = {
  brandContext: "Agent Session",
  languageLabel: "Language",
  detailsOpen: "Hide Details",
  detailsClosed: "Session Details",
  closeDetails: "Close session details",
  connConnected: "Connected",
  connConnecting: "Connecting",
  connDisconnected: "Disconnected",
  connIdle: "Not connected",
  sidebarAuthTitle: "Authorize Agent Connection",
  sidebarSessionTitle: "Session Details",
  connectFormAria: "Connect to remote computer",
  authorizationNote:
    "Select a device and authorize access so the Agent can continue. You can watch the screen or pause control at any time.",
  deviceLabel: "Device",
  connectNewDevice: "Connect new device",
  deviceIdLabel: "Device ID",
  deviceIdPlaceholder: "Enter 9-digit device ID",
  passwordLabel: "Access Password",
  passwordPlaceholderNew: "Enter remote access password",
  passwordPlaceholderSaved: "Leave blank to use saved password",
  showPassword: "Show",
  showPasswordAria: "Show password",
  hidePassword: "Hide",
  hidePasswordAria: "Hide password",
  modeLabel: "Authorization Scope",
  modeObserve: "View screen only",
  modeControl: "Allow Agent control",
  modeHintObserve: "The Agent can view the screen, but cannot use the keyboard or mouse.",
  modeHintControl: "The Agent can control the keyboard and mouse. You can pause at any time.",
  preferencesSummary: "Save & Authorization",
  deviceAliasLabel: "Device label",
  optional: "Optional",
  deviceAliasPlaceholder: "e.g. Work PC",
  saveDevice: "Save device",
  rememberPassword: "Remember password",
  rememberPasswordHint: "Stored in this computer's system keychain",
  rememberUnlock: "Save lock screen password for auto-unlock",
  rememberUnlockHint: "Stored separately in this computer's system keychain",
  authorizeFuture: "Allow automatic connection next time",
  authorizeFutureHint: "Reuses this authorization scope",
  systemUnlockPassword: "System lock screen password",
  advancedSummary: "Advanced Settings",
  serverLabel: "Server",
  portLabel: "Port",
  displayIndexLabel: "Display index",
  connectButton: "Authorize & Connect",
  connectingButton: "Connecting…",
  privacyNote: "Passwords are never sent to the Agent conversation.",
  remoteComputer: "Remote computer",
  accessLabel: "Access",
  accessControl: "View & Control",
  accessObserve: "View only",
  displayLabel: "Display",
  displayNumber: (n) => `Display ${n}`,
  agentStatusLabel: "Agent Status",
  unlockPasswordLabel: "Lock Password",
  unlockCredSaved: "Saved · Auto-unlock",
  unlockCredEnv: "Environment · Auto-unlock",
  unlockCredNone: "Not configured",
  unlockStatusLabel: "Unlock Status",
  recoveryLabel: "Auto-reconnect on disconnect",
  sessionNote: "Closing this page does not disconnect the session.",
  workspaceAria: "Remote screen and session controls",
  remoteScreen: "Remote Screen",
  returnAgent: "Return to Agent",
  pauseAgent: "Pause Agent",
  pauseAgentTitle: "Pause Agent control",
  resumeAgent: "Resume Agent",
  resumeAgentTitle: "Resume Agent control",
  sessionOptions: "Session options",
  attentionUnlock: "Agent is waiting for system unlock",
  enterPassword: "Enter Password",
  frameAria: "Live remote desktop view",
  remoteInputAria: "Remote keyboard input",
  staleBanner: "Screen has not updated recently",
  videoIdle: "Standby",
  videoWaiting: "Waiting for frame",
  videoRecovering: "Recovering video",
  emptyVideoRecoveringTitle: "Recovering the remote video",
  emptyVideoRecoveringDesc: (attempt, limit) => `First frame timed out. Retrying (${attempt}/${limit}).`,
  videoUnavailable: "Video unavailable",
  videoPreview: "Preview",
  videoLive: "Live",
  fpsMeasuring: "Measuring",
  sessionWaiting: "Waiting for device",
  videoRetry: "Reload Video",
  videoBrowser: "Open in Browser",
  emptyNotConnectedTitle: "No device connected",
  emptyNotConnectedDesc: "Select a device and enter the access password.",
  emptyConnectingTitle: "Establishing remote connection",
  emptyConnectingDesc: "Waiting for the remote screen, please wait.",
  emptyEndedTitle: "Session ended",
  emptyEndedDesc: "Reconnect to start a new session.",
  emptyVideoFailedTitle: "Unable to display screen",
  emptyVideoFailedDesc: "The session is still active. Try reloading the video.",
  previewFallbackNotice:
    "Live video is unavailable; switched to embedded preview (up to 1 FPS, no audio). Use the browser panel for smooth video.",
  browserOpenedNotice: "Browser viewer panel opened.",
  menuCaption: "View & Manual Control",
  focusExpand: "Expand view",
  focusRestore: "Restore layout",
  takeOver: "Take over control",
  invertWheel: "Reverse scroll direction",
  audioPlay: "Play audio",
  audioMute: "Mute audio",
  volumeLabel: "Volume",
  disconnect: "Disconnect",
  menuNote: "Disconnecting ends the current remote session.",
  agentRecovering: "Reconnecting…",
  agentWaitingAuth: "Awaiting authorization",
  agentHumanOwn: "Manual control · Agent yielded",
  agentHumanOther: "Manual control active in another panel",
  agentPaused: "Agent control paused",
  agentUnlock: "Agent waiting for system unlock",
  agentObserve: "Agent view-only",
  agentEnabled: "Agent control enabled",
  agentDisabled: "Agent control inactive",
  unlockTitle: "Unlock Remote Computer",
  unlockClose: "Close unlock dialog",
  unlockSubmit: "Unlock",
  unlockCancel: "Cancel",
  unlockToastClose: "Close notification",
  unlockPrompt:
    "Make sure the remote password field is focused, then enter the lock screen password.",
  unlockSubmitting: "Submitting unlock request, please wait.",
  unlockStates: {
    preparing: "Preparing",
    awaiting_password: "Awaiting password",
    submitting: "Submitting",
    submitted: "Submitted",
    verifying: "Verifying",
    verified: "Unlocked",
    cancelled: "Cancelled",
    failed: "Failed",
  },
  unlockToastVerified: "System unlocked",
  unlockToastSubmitted: "Unlock request submitted",
  unlockToastCancelled: "Unlock cancelled",
  unlockToastFailed: "Unlock did not complete",
  unlockToastContinuing: "The Agent will check the screen and continue.",
  unlockToastSaved: "Lock password saved. The Agent will check the screen and continue.",
  unlockToastCheckScreen: "Check the remote screen before trying to unlock again.",
  unlockToastNotConfirmed:
    "The lock password can only be saved after unlock is confirmed. Check the remote screen.",
  unlockToastSaveFailed:
    "Failed to save password. You can reconfigure it with local setup.",
  unlockSubmitError: "Unable to submit unlock request. Check connection status.",
  unlockCancelError: "Unable to cancel unlock request. Check connection status.",
  operationFailed: (code) => `Operation did not complete (${code})`,
  messages: {
    DEVICE_ID_REQUIRED: "Please enter a valid 9-digit device ID.",
    AUDIO_INVALID: "Invalid remote audio format.",
    AUDIO_UNAVAILABLE:
      "No remote audio received yet. Check remote audio capture permissions.",
    HUMAN_CONTROL_ACTIVE:
      "Remote computer is under manual control. Return control to the Agent first.",
    STALE_OBSERVATION: "The screen changed. Wait for a fresh frame before continuing.",
    STALE_CONTROL: "Control ownership changed.",
    INPUT_QUEUE_FULL: "Input was sent too fast; keys were released. Try again shortly.",
    NATIVE_INPUT_UNSUPPORTED: "Update the native CLI to enable manual takeover.",
    VIDEO_UNSUPPORTED:
      "This browser does not support the video format. Use a browser with WebCodecs support.",
    VIDEO_UNAVAILABLE:
      "Video stream is temporarily unavailable. Try reloading, or open in a browser if embedded panels are restricted.",
    VIDEO_FIRST_FRAME_TIMEOUT: "Timed out waiting for the first video frame. Reload the video to try again.",
    VIDEO_POLICY_BLOCKED: "Host security policy blocked the live video connection.",
    server_restarting: "The signaling server is being upgraded.",
    VIDEO_INVALID: "Video format changed. Please reload the video.",
    VIDEO_LIMIT: "Maximum viewer panels reached. Close another panel first.",
    AUTH_FAILED: "Incorrect access password. Please try again.",
    AUTH_REQUIRED: "Enter an access password, or configure credentials using local setup.",
    CONNECTION_FAILED:
      "Connection failed. Check that the remote device is online and server settings match.",
    CONNECTION_TIMEOUT:
      "Timed out waiting for the remote screen. Check the remote device and retry.",
    CONNECTION_LOST:
      "Remote connection was lost. Check the remote device and reconnect.",
    signaling_timeout:
      "Timed out connecting to the signaling server. Check network, proxy, and server status.",
    signaling_disconnected:
      "Signaling connection dropped. Check network, proxy, and server status.",
    signaling_login_failed:
      "Signaling server login failed. Check your server configuration.",
    tls_certificate_error:
      "Signaling server TLS certificate verification failed. Check the certificate and system clock.",
    cli_identity_not_supported:
      "The signaling server must support CLI identity registration. Please update the server.",
    join_request_failed:
      "Failed to send device connection request. Check the signaling connection.",
    incorrect_password: "Incorrect access password. Please try again.",
    device_not_found: "Device ID is invalid or expired. Please verify the device ID.",
    device_offline_or_unavailable:
      "Remote device is unavailable. Check that CrossDesk is online on the remote computer.",
    connection_timeout:
      "Timed out waiting for remote connection. Check the remote device and network.",
    connection_failed:
      "Failed to establish remote connection. Check network and relay server status.",
    connection_lost: "Remote connection was lost. Check network status on both sides.",
    remote_disconnected: "The remote computer disconnected.",
    display_not_available:
      "The selected display is currently unavailable. Check the display index.",
    media_initialization_failed:
      "Failed to initialize local media components. Check the native CLI environment.",
    control_event_overflow:
      "Connection event queue is full. Please reconnect shortly.",
    SESSION_REPLACED: "Connection recovered. Use the updated session.",
    SESSION_LIMIT: "Maximum of 8 active connections reached. Disconnect one first.",
    DEVICE_BUSY: "This device already has an active connection.",
    CREDENTIAL_STORE_UNAVAILABLE:
      "System credential store is unavailable; password was not saved.",
    CREDENTIAL_ROLLBACK_FAILED:
      "Credential save was interrupted. Reconfigure passwords via local setup.",
    PAIRING_REQUIRED:
      "Run the setup --open-panel pairing command from the Agent tool result in your terminal, then reopen the panel.",
    PANEL_UNAUTHORIZED: "Panel authorization expired. Please reopen the panel.",
    VIEW_UNAUTHORIZED: "This panel has expired. Use the most recently opened panel.",
    CONTROL_DENIED:
      "This session does not have control permission, or control is paused.",
    UNLOCK_PENDING: "Complete or cancel the current unlock request first.",
    UNLOCK_CREDENTIAL_REQUIRED: "Please enter the system lock screen password.",
    UNLOCK_EXPIRED:
      "The unlock request expired. Ask the Agent to re-check the lock screen and request again.",
    UNLOCK_NOT_CONFIRMED:
      "System unlock could not be confirmed yet. Check the remote screen.",
    NATIVE_UNLOCK_UNSUPPORTED: "Update the native CLI to enable lock screen unlock.",
    SAVE_DEVICE_REQUIRED: "Save the device first before saving a lock screen password.",
    SAVE_UNLOCK_REQUIRED: "Check the option to save the lock screen password.",
    NATIVE_PACKAGE_MISSING:
      "Platform native CLI binary is missing. Check that optional dependencies were installed.",
    INVALID_ARGUMENT: "Please check the device ID, server, and form inputs.",
    DEVICE_ALIAS_CONFLICT:
      "This label is already used by another device. Choose a different label.",
  },
};

const nb: Strings = {
  brandContext: "Agent-økt",
  languageLabel: "Språk",
  detailsOpen: "Skjul detaljer",
  detailsClosed: "Øktdetaljer",
  closeDetails: "Lukk øktdetaljer",
  connConnected: "Tilkoblet",
  connConnecting: "Kobler til",
  connDisconnected: "Frakoblet",
  connIdle: "Ikke tilkoblet",
  sidebarAuthTitle: "Godkjenn agent-tilkobling",
  sidebarSessionTitle: "Øktdetaljer",
  connectFormAria: "Koble til ekstern datamaskin",
  authorizationNote:
    "Velg en enhet og gi tilgang slik at agenten kan fortsette. Du kan se skjermen eller sette kontrollen på pause når som helst.",
  deviceLabel: "Enhet",
  connectNewDevice: "Koble til ny enhet",
  deviceIdLabel: "Enhets-ID",
  deviceIdPlaceholder: "Skriv inn 9-sifret enhets-ID",
  passwordLabel: "Tilgangspassord",
  passwordPlaceholderNew: "Skriv inn eksternt tilgangspassord",
  passwordPlaceholderSaved: "La stå tomt for å bruke lagret passord",
  showPassword: "Vis",
  showPasswordAria: "Vis passord",
  hidePassword: "Skjul",
  hidePasswordAria: "Skjul passord",
  modeLabel: "Tilgangsnivå",
  modeObserve: "Kun skjermvisning",
  modeControl: "Tillat agent-kontroll",
  modeHintObserve: "Agenten kan se skjermen, men kan ikke bruke tastatur eller mus.",
  modeHintControl: "Agenten kan styre tastatur og mus. Du kan sette på pause når som helst.",
  preferencesSummary: "Lagring og autorisasjon",
  deviceAliasLabel: "Enhetsnavn",
  optional: "Valgfritt",
  deviceAliasPlaceholder: "f.eks. Jobb-PC",
  saveDevice: "Lagre enhet",
  rememberPassword: "Husk passord",
  rememberPasswordHint: "Lagres i denne maskinens nøkkelring",
  rememberUnlock: "Lagre låseskjermpassord for automatisk opplåsing",
  rememberUnlockHint: "Lagres separat i denne maskinens nøkkelring",
  authorizeFuture: "Tillat automatisk tilkobling neste gang",
  authorizeFutureHint: "Gjenbruker dette tilgangsnivået",
  systemUnlockPassword: "Låseskjermpassord",
  advancedSummary: "Avanserte innstillinger",
  serverLabel: "Server",
  portLabel: "Port",
  displayIndexLabel: "Skjermindeks",
  connectButton: "Godkjenn og koble til",
  connectingButton: "Kobler til…",
  privacyNote: "Passord sendes aldri til agent-samtalen.",
  remoteComputer: "Ekstern datamaskin",
  accessLabel: "Tilgang",
  accessControl: "Visning og kontroll",
  accessObserve: "Kun visning",
  displayLabel: "Skjerm",
  displayNumber: (n) => `Skjerm ${n}`,
  agentStatusLabel: "Agent-status",
  unlockPasswordLabel: "Låsepassord",
  unlockCredSaved: "Lagret · Auto-opplåsing",
  unlockCredEnv: "Miljøvariabel · Auto-opplåsing",
  unlockCredNone: "Ikke konfigurert",
  unlockStatusLabel: "Opplåsingsstatus",
  recoveryLabel: "Koble til automatisk ved brudd",
  sessionNote: "Å lukke denne siden kobler ikke fra økten.",
  workspaceAria: "Ekstern skjerm og øktkontroller",
  remoteScreen: "Ekstern skjerm",
  returnAgent: "Gi tilbake til agent",
  pauseAgent: "Sett agent på pause",
  pauseAgentTitle: "Sett agent-kontroll på pause",
  resumeAgent: "Gjenoppta agent",
  resumeAgentTitle: "Gjenoppta agent-kontroll",
  sessionOptions: "Øktalternativer",
  attentionUnlock: "Agenten venter på systemopplåsing",
  enterPassword: "Skriv inn passord",
  frameAria: "Direktevisning av eksternt skrivebord",
  remoteInputAria: "Ekstern tastaturinndata",
  staleBanner: "Skjermen har ikke blitt oppdatert nylig",
  videoIdle: "Klar",
  videoWaiting: "Venter på bilde",
  videoRecovering: "Gjenoppretter bildet",
  emptyVideoRecoveringTitle: "Gjenoppretter bildet fra fjernenheten",
  emptyVideoRecoveringDesc: (attempt, limit) => `Første bilde kom ikke i tide. Prøver igjen (${attempt}/${limit}).`,
  videoUnavailable: "Video utilgjengelig",
  videoPreview: "Forhåndsvisning",
  videoLive: "Direkte",
  fpsMeasuring: "Måler",
  sessionWaiting: "Venter på enhet",
  videoRetry: "Last inn bilde på nytt",
  videoBrowser: "Åpne i nettleser",
  emptyNotConnectedTitle: "Ingen enhet tilkoblet",
  emptyNotConnectedDesc: "Velg en enhet og skriv inn tilgangspassordet.",
  emptyConnectingTitle: "Oppretter ekstern tilkobling",
  emptyConnectingDesc: "Venter på den eksterne skjermen, vennligst vent.",
  emptyEndedTitle: "Økten er avsluttet",
  emptyEndedDesc: "Koble til på nytt for å starte en ny økt.",
  emptyVideoFailedTitle: "Kan ikke vise skjermen",
  emptyVideoFailedDesc: "Økten er fortsatt aktiv. Prøv å laste inn bildet på nytt.",
  previewFallbackNotice:
    "Direktevideo er utilgjengelig; byttet til innebygd forhåndsvisning (opptil 1 FPS, uten lyd). Bruk nettleserpanelet for jevn video.",
  browserOpenedNotice: "Nettleserpanelet er åpnet.",
  menuCaption: "Visning og manuell kontroll",
  focusExpand: "Utvid visning",
  focusRestore: "Gjenopprett visning",
  takeOver: "Ta over kontroll",
  invertWheel: "Snu rulleretningen",
  audioPlay: "Spill av lyd",
  audioMute: "Demp lyd",
  volumeLabel: "Volum",
  disconnect: "Koble fra",
  menuNote: "Frakobling avslutter gjeldende ekstern økt.",
  agentRecovering: "Kobler til på nytt…",
  agentWaitingAuth: "Venter på godkjenning",
  agentHumanOwn: "Manuell kontroll · Agenten har gitt fra seg kontroll",
  agentHumanOther: "Manuell kontroll aktiv i et annet panel",
  agentPaused: "Agent-kontroll på pause",
  agentUnlock: "Agenten venter på systemopplåsing",
  agentObserve: "Agent kun visning",
  agentEnabled: "Agent-kontroll aktivert",
  agentDisabled: "Agent-kontroll inaktiv",
  unlockTitle: "Lås opp ekstern datamaskin",
  unlockClose: "Lukk opplåsingsdialog",
  unlockSubmit: "Lås opp",
  unlockCancel: "Avbryt",
  unlockToastClose: "Lukk varsel",
  unlockPrompt:
    "Kontroller at passordfeltet på den eksterne skjermen er i fokus, og skriv inn låseskjermpassordet.",
  unlockSubmitting: "Sender opplåsingsforespørsel, vennligst vent.",
  unlockStates: {
    preparing: "Forbereder",
    awaiting_password: "Venter på passord",
    submitting: "Sender",
    submitted: "Sendt",
    verifying: "Bekrefter",
    verified: "Opplåst",
    cancelled: "Avbrutt",
    failed: "Mislyktes",
  },
  unlockToastVerified: "Systemet er låst opp",
  unlockToastSubmitted: "Opplåsingsforespørsel sendt",
  unlockToastCancelled: "Opplåsing avbrutt",
  unlockToastFailed: "Opplåsing ble ikke fullført",
  unlockToastContinuing: "Agenten sjekker skjermen og fortsetter oppgaven.",
  unlockToastSaved: "Låsepassord lagret. Agenten sjekker skjermen og fortsetter.",
  unlockToastCheckScreen: "Sjekk den eksterne skjermen før du prøver å låse opp igjen.",
  unlockToastNotConfirmed:
    "Låsepassordet lagres først når opplåsing er bekreftet. Sjekk den eksterne skjermen.",
  unlockToastSaveFailed:
    "Kunne ikke lagre passordet. Du kan konfigurere det på nytt med lokal setup.",
  unlockSubmitError: "Kan ikke sende opplåsingsforespørsel. Sjekk tilkoblingsstatus.",
  unlockCancelError: "Kan ikke avbryte opplåsingsforespørsel. Sjekk tilkoblingsstatus.",
  operationFailed: (code) => `Handlingen ble ikke fullført (${code})`,
  messages: {
    DEVICE_ID_REQUIRED: "Skriv inn en gyldig 9-sifret enhets-ID.",
    AUDIO_INVALID: "Ugyldig eksternt lydformat.",
    AUDIO_UNAVAILABLE:
      "Ingen ekstern lyd mottatt ennå. Sjekk tillatelser for lydopptak på den eksterne maskinen.",
    HUMAN_CONTROL_ACTIVE:
      "Den eksterne maskinen styres manuelt. Gi kontrollen tilbake til agenten først.",
    STALE_OBSERVATION: "Skjermen har endret seg. Vent på nytt bilde før du fortsetter.",
    STALE_CONTROL: "Kontrolleierskapet ble endret.",
    INPUT_QUEUE_FULL: "Inndata ble sendt for raskt; taster ble sluppet. Prøv igjen straks.",
    NATIVE_INPUT_UNSUPPORTED: "Oppdater native CLI for å aktivere manuell overtakelse.",
    VIDEO_UNSUPPORTED:
      "Nettleseren støtter ikke dette videoformatet. Bruk en nettleser med WebCodecs-støtte.",
    VIDEO_UNAVAILABLE:
      "Videostrømmen er midlertidig utilgjengelig. Prøv å laste inn på nytt eller åpne i nettleseren.",
    VIDEO_FIRST_FRAME_TIMEOUT: "Ventetiden på første videobilde utløp. Last inn bildet på nytt for å prøve igjen.",
    VIDEO_POLICY_BLOCKED: "Sikkerhetspolicy blokkerte direktevideotilkoblingen.",
    server_restarting: "Signalserveren oppgraderes.",
    VIDEO_INVALID: "Videoformatet endret seg. Last inn bildet på nytt.",
    VIDEO_LIMIT: "Maks antall visningspaneler nådd. Lukk et annet panel først.",
    AUTH_FAILED: "Feil tilgangspassord. Prøv igjen.",
    AUTH_REQUIRED: "Skriv inn tilgangspassord eller konfigurer legitimasjon i lokal setup.",
    CONNECTION_FAILED:
      "Tilkobling mislyktes. Sjekk at enheten er på nett og at serverinnstillingene stemmer.",
    CONNECTION_TIMEOUT:
      "Tidsavbrudd ved venting på ekstern skjerm. Sjekk enheten og prøv igjen.",
    CONNECTION_LOST:
      "Den eksterne tilkoblingen ble brutt. Sjekk enheten og koble til på nytt.",
    signaling_timeout:
      "Tidsavbrudd mot signalserveren. Sjekk nettverk, proxy og serverstatus.",
    signaling_disconnected:
      "Signaltilkoblingen ble brutt. Sjekk nettverk, proxy og serverstatus.",
    signaling_login_failed:
      "Innlogging til signalserveren mislyktes. Sjekk serverkonfigurasjonen.",
    tls_certificate_error:
      "Sertifikatvalidering mot signalserveren mislyktes. Sjekk sertifikat og systemklokke.",
    cli_identity_not_supported:
      "Signalserveren må støtte CLI-identitetsregistrering. Oppdater serveren.",
    join_request_failed:
      "Kunne ikke sende tilkoblingsforespørsel. Sjekk signaltilkoblingen.",
    incorrect_password: "Feil tilgangspassord. Prøv igjen.",
    device_not_found: "Enhets-ID er ugyldig eller utløpt. Kontroller enhets-ID.",
    device_offline_or_unavailable:
      "Den eksterne enheten er utilgjengelig. Sjekk at CrossDesk er tilkoblet der.",
    connection_timeout:
      "Tidsavbrudd ved opprettelse av tilkobling. Sjekk enheten og nettverket.",
    connection_failed:
      "Kunne ikke opprette ekstern tilkobling. Sjekk nettverk og reléserver.",
    connection_lost: "Den eksterne tilkoblingen ble brutt. Sjekk nettverket på begge sider.",
    remote_disconnected: "Den eksterne maskinen koblet fra.",
    display_not_available:
      "Valgt skjerm er utilgjengelig. Kontroller skjermindeksen.",
    media_initialization_failed:
      "Kunne ikke starte lokale mediekomponenter. Sjekk native CLI-miljøet.",
    control_event_overflow: "Hendelseskøen er full. Koble til på nytt om et øyeblikk.",
    SESSION_REPLACED: "Tilkoblingen ble gjenopprettet. Bruk den oppdaterte økten.",
    SESSION_LIMIT: "Maks 8 aktive tilkoblinger nådd. Koble fra én først.",
    DEVICE_BUSY: "Denne enheten har allerede en aktiv tilkobling.",
    CREDENTIAL_STORE_UNAVAILABLE:
      "Systemets nøkkelring er utilgjengelig; passordet ble ikke lagret.",
    CREDENTIAL_ROLLBACK_FAILED:
      "Passordlagring ble avbrutt. Konfigurer passord på nytt i lokal setup.",
    PAIRING_REQUIRED:
      "Kjør setup --open-panel-kommandoen fra agent-verktøyet i terminalen, og åpne panelet på nytt.",
    PANEL_UNAUTHORIZED: "Panelautorisasjonen utløp. Åpne panelet på nytt.",
    VIEW_UNAUTHORIZED: "Dette panelet har utløpt. Bruk det sist åpnede panelet.",
    CONTROL_DENIED:
      "Denne økten har ikke kontrolltillatelse, eller kontrollen er satt på pause.",
    UNLOCK_PENDING: "Fullfør eller avbryt gjeldende opplåsingsforespørsel først.",
    UNLOCK_CREDENTIAL_REQUIRED: "Skriv inn låseskjermpassordet.",
    UNLOCK_EXPIRED:
      "Opplåsingsforespørselen utløp. Be agenten sjekke låseskjermen og prøve igjen.",
    UNLOCK_NOT_CONFIRMED:
      "Opplåsing er ikke bekreftet ennå. Sjekk den eksterne skjermen.",
    NATIVE_UNLOCK_UNSUPPORTED: "Oppdater native CLI for å aktivere skjermopplåsing.",
    SAVE_DEVICE_REQUIRED: "Lagre enheten før du lagrer låseskjermpassord.",
    SAVE_UNLOCK_REQUIRED: "Kryss av for å lagre låseskjermpassord.",
    NATIVE_PACKAGE_MISSING:
      "Plattformens native CLI mangler. Sjekk at optional dependencies ble installert.",
    INVALID_ARGUMENT: "Kontroller enhets-ID, server og skjemafeltene.",
    DEVICE_ALIAS_CONFLICT:
      "Dette navnet brukes allerede av en annen enhet. Velg et annet navn.",
  },
};

const zhCN: Strings = {
  brandContext: "Agent 会话",
  languageLabel: "语言",
  detailsOpen: "收起详情",
  detailsClosed: "会话详情",
  closeDetails: "关闭会话详情",
  connConnected: "已连接",
  connConnecting: "正在连接",
  connDisconnected: "未连接",
  connIdle: "未连接",
  sidebarAuthTitle: "授权 Agent 连接",
  sidebarSessionTitle: "会话详情",
  connectFormAria: "连接远程电脑",
  authorizationNote:
    "选择设备并授权后，Agent 将继续任务。你可以在这里查看画面或暂停控制。",
  deviceLabel: "设备",
  connectNewDevice: "连接新设备",
  deviceIdLabel: "设备 ID",
  deviceIdPlaceholder: "输入 9 位设备 ID",
  passwordLabel: "访问密码",
  passwordPlaceholderNew: "输入远端访问密码",
  passwordPlaceholderSaved: "留空使用已保存的密码",
  showPassword: "显示",
  showPasswordAria: "显示密码",
  hidePassword: "隐藏",
  hidePasswordAria: "隐藏密码",
  modeLabel: "授权范围",
  modeObserve: "仅查看画面",
  modeControl: "允许 Agent 操作",
  modeHintObserve: "Agent 可以查看屏幕，无法操作键鼠。",
  modeHintControl: "Agent 可以操作键鼠，你可以随时暂停。",
  preferencesSummary: "保存与授权",
  deviceAliasLabel: "设备备注",
  optional: "可选",
  deviceAliasPlaceholder: "例如：工作电脑",
  saveDevice: "保存设备",
  rememberPassword: "记住密码",
  rememberPasswordHint: "保存在本机系统凭据库",
  rememberUnlock: "保存锁屏密码并允许自动解锁",
  rememberUnlockHint: "独立保存在本机系统凭据库",
  authorizeFuture: "允许下次自动连接",
  authorizeFutureHint: "沿用本次授权范围",
  systemUnlockPassword: "系统锁屏密码",
  advancedSummary: "高级设置",
  serverLabel: "服务器",
  portLabel: "端口",
  displayIndexLabel: "显示器索引",
  connectButton: "授权并连接",
  connectingButton: "正在连接…",
  privacyNote: "密码不会发送到 Agent 对话中。",
  remoteComputer: "远程电脑",
  accessLabel: "访问权限",
  accessControl: "查看与操作",
  accessObserve: "仅查看",
  displayLabel: "显示器",
  displayNumber: (n) => `显示器 ${n}`,
  agentStatusLabel: "Agent 状态",
  unlockPasswordLabel: "锁屏密码",
  unlockCredSaved: "已保存 · 自动解锁",
  unlockCredEnv: "环境变量 · 自动解锁",
  unlockCredNone: "待配置",
  unlockStatusLabel: "解锁状态",
  recoveryLabel: "断线自动恢复",
  sessionNote: "关闭页面不会断开连接。",
  workspaceAria: "远程画面与会话控制",
  remoteScreen: "远程画面",
  returnAgent: "交还 Agent",
  pauseAgent: "暂停 Agent",
  pauseAgentTitle: "暂停 Agent 控制",
  resumeAgent: "恢复 Agent",
  resumeAgentTitle: "恢复 Agent 控制",
  sessionOptions: "会话选项",
  attentionUnlock: "Agent 等待系统解锁",
  enterPassword: "输入密码",
  frameAria: "远程桌面实时画面",
  remoteInputAria: "远程键盘输入",
  staleBanner: "画面暂未更新",
  videoIdle: "待连接",
  videoWaiting: "等待画面",
  videoRecovering: "正在恢复画面",
  emptyVideoRecoveringTitle: "正在恢复远端画面",
  emptyVideoRecoveringDesc: (attempt, limit) => `等待首帧超时，正在重试 (${attempt}/${limit}).`,
  videoUnavailable: "画面不可用",
  videoPreview: "预览",
  videoLive: "实时",
  fpsMeasuring: "测量中",
  sessionWaiting: "等待设备连接",
  videoRetry: "重新加载画面",
  videoBrowser: "在浏览器中观看",
  emptyNotConnectedTitle: "未连接设备",
  emptyNotConnectedDesc: "选择设备并输入访问密码。",
  emptyConnectingTitle: "正在建立远程连接",
  emptyConnectingDesc: "正在等待远端画面，请稍候。",
  emptyEndedTitle: "会话已结束",
  emptyEndedDesc: "请重新连接设备。",
  emptyVideoFailedTitle: "暂时无法显示画面",
  emptyVideoFailedDesc: "会话仍然保留。请尝试重新加载画面。",
  previewFallbackNotice:
    "实时视频不可用，已切换为内嵌预览：最高每秒 1 帧，不含声音。需要流畅画面时可使用浏览器面板。",
  browserOpenedNotice: "浏览器观看面板已打开。",
  menuCaption: "查看与人工干预",
  focusExpand: "放大画面",
  focusRestore: "还原布局",
  takeOver: "人工接管",
  invertWheel: "翻转滚轮方向",
  audioPlay: "播放声音",
  audioMute: "静音",
  volumeLabel: "音量",
  disconnect: "断开连接",
  menuNote: "断开会结束当前远程会话。",
  agentRecovering: "正在恢复连接",
  agentWaitingAuth: "等待授权",
  agentHumanOwn: "人工接管中 · Agent 已让出控制",
  agentHumanOther: "其他面板正在人工操作",
  agentPaused: "Agent 控制已暂停",
  agentUnlock: "Agent 等待系统解锁",
  agentObserve: "Agent 仅查看",
  agentEnabled: "Agent 控制已启用",
  agentDisabled: "Agent 控制未启用",
  unlockTitle: "解锁远程电脑",
  unlockClose: "关闭解锁弹窗",
  unlockSubmit: "解锁",
  unlockCancel: "取消解锁",
  unlockToastClose: "关闭解锁提示",
  unlockPrompt: "请确认远端系统密码框已聚焦，然后输入锁屏密码。",
  unlockSubmitting: "正在提交解锁，请稍候。",
  unlockStates: {
    preparing: "准备中",
    awaiting_password: "等待密码",
    submitting: "提交中",
    submitted: "已提交",
    verifying: "验证中",
    verified: "已解锁",
    cancelled: "已取消",
    failed: "提交失败",
  },
  unlockToastVerified: "系统已解锁",
  unlockToastSubmitted: "解锁请求已提交",
  unlockToastCancelled: "解锁已取消",
  unlockToastFailed: "解锁操作未完成",
  unlockToastContinuing: "Agent 将检查画面并继续任务。",
  unlockToastSaved: "锁屏密码已保存，Agent 将检查画面并继续任务。",
  unlockToastCheckScreen: "请检查远端画面后再发起解锁。",
  unlockToastNotConfirmed: "锁屏密码需要在解锁确认后保存，请检查远端画面。",
  unlockToastSaveFailed: "密码保存失败，可通过本机 setup 重新配置。",
  unlockSubmitError: "解锁请求暂时无法提交，请检查连接状态。",
  unlockCancelError: "取消请求暂时无法提交，请检查连接状态。",
  operationFailed: (code) => `操作未完成（${code}）`,
  messages: {
    DEVICE_ID_REQUIRED: "请输入有效的 9 位设备 ID。",
    AUDIO_INVALID: "远端音频格式无效。",
    AUDIO_UNAVAILABLE: "尚未收到远端声音，请检查远端音频捕获权限。",
    HUMAN_CONTROL_ACTIVE: "远端正在由人工操作，请先交还 Agent。",
    STALE_OBSERVATION: "画面已变化，请等待新画面后继续操作。",
    STALE_CONTROL: "控制权已交接。",
    INPUT_QUEUE_FULL: "输入过快，已释放按键，请稍后继续。",
    NATIVE_INPUT_UNSUPPORTED: "请更新原生 CLI 以启用人工接管。",
    VIDEO_UNSUPPORTED: "当前浏览器不支持此视频格式，请使用支持 WebCodecs 的浏览器。",
    VIDEO_UNAVAILABLE:
      "视频通道暂不可用。可重新加载画面；内嵌面板受限时请在浏览器中观看。",
    VIDEO_FIRST_FRAME_TIMEOUT: "等待视频首帧超时。可重新加载画面。",
    VIDEO_POLICY_BLOCKED: "宿主的安全策略阻止了实时视频连接。",
    server_restarting: "服务器升级中",
    VIDEO_INVALID: "视频格式发生变化，请重新加载画面。",
    VIDEO_LIMIT: "观看面板数量已达上限，请关闭其他面板。",
    AUTH_FAILED: "访问密码错误，请重新输入。",
    AUTH_REQUIRED: "请输入访问密码，或在本机 setup 中配置凭据。",
    CONNECTION_FAILED: "连接失败，请检查设备是否在线及服务器设置。",
    CONNECTION_TIMEOUT: "等待远端画面超时，请检查远端状态后重试。",
    CONNECTION_LOST: "远程连接已中断。请检查远端状态并重新连接。",
    signaling_timeout: "连接信令服务器超时，请检查本机网络、代理和服务器状态。",
    signaling_disconnected: "信令连接已中断，请检查本机网络、代理和服务器状态。",
    signaling_login_failed: "信令服务器登录失败，请检查服务器配置。",
    tls_certificate_error: "信令服务器证书验证失败，请检查证书和本机时间。",
    cli_identity_not_supported: "信令服务器需要支持 CLI 身份注册，请更新服务器。",
    join_request_failed: "发送设备连接请求失败，请检查信令连接。",
    incorrect_password: "访问密码错误，请重新输入。",
    device_not_found: "设备 ID 无效或已过期，请确认设备 ID。",
    device_offline_or_unavailable: "远端设备暂不可连接，请检查被控端的在线状态。",
    connection_timeout: "等待远端连接超时，请检查被控端和网络状态。",
    connection_failed: "远端连接建立失败，请检查双方网络和中继服务器状态。",
    connection_lost: "远端连接已中断，请检查双方网络状态。",
    remote_disconnected: "远端已断开连接。",
    display_not_available: "所选显示器当前不可用，请检查显示器索引。",
    media_initialization_failed: "本机媒体组件初始化失败，请检查原生 CLI 运行环境。",
    control_event_overflow: "连接事件队列已满，请稍后重新连接。",
    SESSION_REPLACED: "连接已恢复，请使用更新后的会话。",
    SESSION_LIMIT: "活动连接已达到八个，请先断开一个连接。",
    DEVICE_BUSY: "此设备已有活动连接。",
    CREDENTIAL_STORE_UNAVAILABLE: "系统凭据库不可用，密码未保存。",
    CREDENTIAL_ROLLBACK_FAILED: "凭据保存中断，请通过本机 setup 重新配置密码。",
    PAIRING_REQUIRED:
      "请在终端运行 Agent 工具结果中的 setup --open-panel 配对命令，再打开面板。",
    PANEL_UNAUTHORIZED: "面板授权已失效，请重新打开。",
    VIEW_UNAUTHORIZED: "此面板已失效，请使用最新打开的面板。",
    CONTROL_DENIED: "当前会话没有控制权限，或已被人工暂停。",
    UNLOCK_PENDING: "请先完成或取消当前解锁请求。",
    UNLOCK_CREDENTIAL_REQUIRED: "请输入系统锁屏密码。",
    UNLOCK_EXPIRED: "解锁请求已失效，请让 Agent 重新观察锁屏并发起请求。",
    UNLOCK_NOT_CONFIRMED: "系统解锁状态尚待确认，请检查远端画面。",
    NATIVE_UNLOCK_UNSUPPORTED: "请更新原生 CLI，以启用锁屏解锁。",
    SAVE_DEVICE_REQUIRED: "请先保存设备，再保存锁屏密码。",
    SAVE_UNLOCK_REQUIRED: "请勾选保存锁屏密码。",
    NATIVE_PACKAGE_MISSING:
      "缺少对应平台的 CLI 运行组件，请检查包安装是否启用了 optional dependencies。",
    INVALID_ARGUMENT: "请检查设备 ID、服务器和输入内容。",
    DEVICE_ALIAS_CONFLICT: "这个备注已属于另一台设备，请换一个备注。",
  },
};

export const translations: Record<Language, Strings> = {
  en,
  nb,
  "zh-CN": zhCN,
};
