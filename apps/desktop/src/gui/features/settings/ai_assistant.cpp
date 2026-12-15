/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#include "features/settings/ai_assistant.h"

#include <httplib.h>
#include <libyuv.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "features/support/gemini_live_protocol.h"
#include "nv12_scaler.h"
#include "rd_log.h"
#include "thumbnail/stb_image_write.h"

namespace crossdesk {
namespace {

using json = nlohmann::json;

struct ToolSpec {
  const char* name;
  const char* description;
  const char* schema_json;
};

const std::vector<ToolSpec>& GetToolSpecs() {
  static const std::vector<ToolSpec> kSpecs = {
      {"crossdesk_get_session",
       "Get active remote session info including remote ID, hostname, resolved "
       "IP/address, displays, selected display, video resolution, connection "
       "mode, latency, and audio/privacy/control status.",
       R"({"type":"object","properties":{},"additionalProperties":false})"},
      {"crossdesk_screenshot",
       "Capture a fresh screenshot of the active remote display. Returns the "
       "image and its pixel dimensions (width, height) for coordinate actions.",
       R"json({"type":"object","properties":{"max_edge":{"type":"integer","description":"Max image edge in pixels (default 1024, max 1600)"}},"additionalProperties":false})json"},
      {"crossdesk_action",
       "Execute an input action on the remote desktop. Coordinates (x, y) are "
       "pixels in the latest crossdesk_screenshot image (or 0..1 normalized if "
       "normalized=true). Supported type values: click, double_click, "
       "right_click, move, scroll, type_text, key_press, hotkey.",
       R"({"type":"object","properties":{"type":{"type":"string","enum":["click","double_click","right_click","move","scroll","type_text","key_press","hotkey"]},"x":{"type":"number"},"y":{"type":"number"},"normalized":{"type":"boolean"},"delta_x":{"type":"number"},"delta_y":{"type":"number"},"text":{"type":"string"},"key":{"type":"string"},"keys":{"type":"array","items":{"type":"string"}}},"required":["type"],"additionalProperties":false})"},
      {"crossdesk_select_display",
       "Switch the active remote monitor by 0-based display_index.",
       R"({"type":"object","properties":{"display_index":{"type":"integer","minimum":0}},"required":["display_index"],"additionalProperties":false})"},
      {"crossdesk_clipboard_get",
       "Read the current text clipboard.",
       R"({"type":"object","properties":{},"additionalProperties":false})"},
      {"crossdesk_clipboard_set",
       "Set clipboard text and sync it to the remote host.",
       R"({"type":"object","properties":{"text":{"type":"string"}},"required":["text"],"additionalProperties":false})"},
      {"crossdesk_files_list",
       "List files and directories on the remote host (empty path = remote home "
       "directory). Set open_window=true to also open the native two-column "
       "File Transfer window.",
       R"({"type":"object","properties":{"path":{"type":"string"},"open_window":{"type":"boolean"}},"additionalProperties":false})"},
      {"crossdesk_files_transfer",
       "Transfer files between local machine and remote host via CrossDesk "
       "native file transfer. direction='upload' sends local paths to remote "
       "destination; direction='download' fetches remote paths to local "
       "destination. Set open_window=true to show the native two-column File "
       "Transfer window with live progress.",
       R"({"type":"object","properties":{"direction":{"type":"string","enum":["upload","download"]},"paths":{"type":"array","items":{"type":"string"}},"destination":{"type":"string"},"open_window":{"type":"boolean"}},"required":["direction","paths","destination"],"additionalProperties":false})"},
      {"crossdesk_open_file_transfer",
       "Open the native two-column (Local | Remote) File Transfer window for "
       "this host.",
       R"({"type":"object","properties":{},"additionalProperties":false})"},
      {"crossdesk_ssh_exec",
       "Run a shell command on the remote host over SSH. By default executes "
       "non-interactively and returns stdout/stderr/exit_code. Set "
       "open_window=true to launch the user's configured terminal client "
       "showing the SSH command live.",
       R"({"type":"object","properties":{"command":{"type":"string"},"open_window":{"type":"boolean"},"user":{"type":"string"},"port":{"type":"integer"}},"required":["command"],"additionalProperties":false})"},
      {"crossdesk_ssh_open",
       "Open the built-in interactive SSH terminal window attached to this "
       "remote host so both the user and AI can enter commands and watch live "
       "output.",
       R"({"type":"object","properties":{"user":{"type":"string"},"port":{"type":"integer"}},"additionalProperties":false})"},
      {"crossdesk_terminal_read",
       "Read output from a live attached SSH terminal tab without pulling full "
       "history every time. Use mode='since_last_pull' (default) to fetch only "
       "new lines since your last pull, mode='last_lines' with last_lines=N to "
       "pull the last N lines, or mode='history' for older history. Optional "
       "session_id targets a specific tab (defaults to this AI's focused tab).",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"mode":{"type":"string","enum":["since_last_pull","last_lines","history"]},"last_lines":{"type":"integer","minimum":1,"maximum":2000},"include_screen":{"type":"boolean"},"cursor_id":{"type":"string"},"open_window":{"type":"boolean"}},"additionalProperties":false})"},
      {"crossdesk_terminal_watch",
       "Surveil / monitor a running terminal process live without using "
       "crossdesk_ssh_exec('sleep ...'). Waits until output settles for "
       "idle_ms after new output, matches until_pattern, hits timeout_ms, the "
       "session ends, or the user cancels. Read-only (always allowed regardless "
       "of Human/AI handover).",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"timeout_ms":{"type":"integer","minimum":200,"maximum":60000},"idle_ms":{"type":"integer","minimum":0,"maximum":30000},"until_pattern":{"type":"string"},"include_screen":{"type":"boolean"},"cursor_id":{"type":"string"}},"additionalProperties":false})"},
      {"crossdesk_terminal_write",
       "Enter a command or control sequence into a live attached SSH terminal "
       "tab so it runs and displays live output on screen. Automatically waits "
       "briefly and returns only the new output lines produced since before the "
       "command.",
       R"json({"type":"object","properties":{"session_id":{"type":"string"},"command":{"type":"string"},"press_enter":{"type":"boolean"},"control":{"type":"string","description":"Optional control/special key instead of text (e.g. none, ctrl_c, ctrl_z, ctrl_d, ctrl_backslash, ctrl_a..ctrl_z, esc, tab, enter, up, down, left, right)"},"wait_ms":{"type":"integer","minimum":0,"maximum":15000},"include_screen":{"type":"boolean"},"cursor_id":{"type":"string"},"open_window":{"type":"boolean"}},"additionalProperties":false})json"},
      {"crossdesk_terminal_control",
       "Interrupt or control a running terminal process with Ctrl keyboard "
       "commands (ctrl_c, ctrl_z, ctrl_d, ctrl_backslash, ctrl_a..ctrl_z, "
       "ctrl_l, ctrl_u, ctrl_k, ctrl_w, ctrl_x, ctrl_o, ctrl_s, ctrl_q, etc.) "
       "or special keys (esc, tab, shift_tab, enter, backspace, delete, up, "
       "down, left, right, home, end, page_up, page_down, f1..f12, alt_<key>), "
       "or a keys sequence (which can include single characters like 'y', 'n', "
       "'q'). Respects Human/AI handover lock.",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"key":{"type":"string"},"keys":{"type":"array","items":{"type":"string"}},"repeat":{"type":"integer","minimum":1,"maximum":10},"delay_ms":{"type":"integer","minimum":0,"maximum":2000},"wait_ms":{"type":"integer","minimum":0,"maximum":15000},"include_screen":{"type":"boolean"},"cursor_id":{"type":"string"}},"additionalProperties":false})"},
      {"crossdesk_terminal_list_sessions",
       "List all parallel SSH terminal tabs/sessions in the terminal window "
       "with status, running state, AI busy/control state, which tab this AI "
       "is focused on, which tab the human user currently sees, idle time, "
       "unread internal messages, and recent output preview.",
       R"({"type":"object","properties":{},"additionalProperties":false})"},
      {"crossdesk_terminal_create_session",
       "Open a new parallel SSH terminal tab with its own independent PTY and "
       "AI session.",
       R"({"type":"object","properties":{"title":{"type":"string"},"user":{"type":"string"},"port":{"type":"integer"},"switch_ai_focus":{"type":"boolean"},"switch_user_view":{"type":"boolean"}},"additionalProperties":false})"},
      {"crossdesk_terminal_switch_session",
       "Switch THIS AI session's active working terminal tab to session_id "
       "WITHOUT changing which tab the human user sees on screen. Subsequent "
       "read/watch/write/control calls without an explicit session_id target "
       "this tab.",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"read_tail_lines":{"type":"integer","minimum":0,"maximum":200}},"required":["session_id"],"additionalProperties":false})"},
      {"crossdesk_terminal_set_user_view",
       "Switch which terminal tab the human user currently sees on screen "
       "(separate from the AI's own working session). Optionally set "
       "also_switch_ai_focus=true to also target it yourself.",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"reason":{"type":"string"},"also_switch_ai_focus":{"type":"boolean"}},"required":["session_id"],"additionalProperties":false})"},
      {"crossdesk_terminal_send_message",
       "Send an internal message from this terminal's AI session to another "
       "terminal tab's AI session (or 'all' to broadcast). Set trigger_ai=true "
       "to wake an idle peer AI session so parallel sessions can actively "
       "coordinate.",
       R"({"type":"object","properties":{"to_session_id":{"type":"string"},"message":{"type":"string"},"trigger_ai":{"type":"boolean"}},"required":["to_session_id","message"],"additionalProperties":false})"},
      {"crossdesk_terminal_read_messages",
       "Read internal messages sent to this terminal AI session (or a "
       "specified session_id) by other parallel terminal AI sessions.",
       R"({"type":"object","properties":{"session_id":{"type":"string"},"unread_only":{"type":"boolean"},"mark_read":{"type":"boolean"}},"additionalProperties":false})"},
      {"crossdesk_browser_open",
       "Open an HTTP/HTTPS URL on the remote host in the user's configured "
       "browser. Supports {host} placeholder (e.g. http://{host}:8080).",
       R"({"type":"object","properties":{"url":{"type":"string"}},"required":["url"],"additionalProperties":false})"},
      {"crossdesk_system_command",
       "Send a system command to the remote host: 'lock' (lock screen) or "
       "'send_sas' (Ctrl+Alt+Del on Windows).",
       R"({"type":"object","properties":{"command":{"type":"string","enum":["lock","send_sas"]}},"required":["command"],"additionalProperties":false})"},
      {"crossdesk_video_settings",
       "Adjust remote video stream settings: quality (0=low, 1=medium, "
       "2=high), fps (30 or 60), preference (0=fps, 1=quality, 2=balanced).",
       R"({"type":"object","properties":{"quality":{"type":"integer","minimum":0,"maximum":2},"fps":{"type":"integer","minimum":30,"maximum":60,"description":"Target frame rate: 30 or 60"},"preference":{"type":"integer","minimum":0,"maximum":2}},"additionalProperties":false})"},
  };
  return kSpecs;
}

std::string Base64Encode(const uint8_t* data, size_t len) {
  static constexpr char kTable[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((len + 2) / 3) * 4);
  for (size_t i = 0; i < len; i += 3) {
    const uint32_t a = data[i];
    const uint32_t b = (i + 1 < len) ? data[i + 1] : 0;
    const uint32_t c = (i + 2 < len) ? data[i + 2] : 0;
    const uint32_t triple = (a << 16) | (b << 8) | c;
    out.push_back(kTable[(triple >> 18) & 0x3F]);
    out.push_back(kTable[(triple >> 12) & 0x3F]);
    out.push_back((i + 1 < len) ? kTable[(triple >> 6) & 0x3F] : '=');
    out.push_back((i + 2 < len) ? kTable[triple & 0x3F] : '=');
  }
  return out;
}

void SplitOriginAndBasePath(const std::string& url,
                            std::string* origin_out,
                            std::string* path_out) {
  const auto scheme_pos = url.find("://");
  if (scheme_pos == std::string::npos) {
    *origin_out = url;
    *path_out = "";
    return;
  }
  const auto path_pos = url.find('/', scheme_pos + 3);
  if (path_pos == std::string::npos) {
    *origin_out = url;
    *path_out = "";
    return;
  }
  *origin_out = url.substr(0, path_pos);
  *path_out = url.substr(path_pos);
  while (!path_out->empty() && path_out->back() == '/') {
    path_out->pop_back();
  }
}

void ConfigureClient(httplib::Client& cli) {
  cli.set_connection_timeout(15);
  cli.set_read_timeout(90);
  cli.set_write_timeout(30);
  // Never automatically follow redirects on authenticated LLM API requests;
  // redirects could leak API keys to untrusted or plaintext HTTP endpoints.
  cli.set_follow_location(false);
#if defined(CPPHTTPLIB_OPENSSL_SUPPORT) && defined(__linux__)
  std::error_code ec;
  for (const char* ca :
       {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/cert.pem"}) {
    if (std::filesystem::exists(ca, ec)) {
      cli.set_ca_cert_path(ca, "");
      break;
    }
  }
#endif
}

struct ParsedHttpResponse {
  bool ok = false;
  int status = 0;
  json body;
  std::string error;
};

ParsedHttpResponse GetJson(const std::string& full_url,
                           const httplib::Headers& headers) {
  ParsedHttpResponse res;
  std::string origin;
  std::string path;
  SplitOriginAndBasePath(full_url, &origin, &path);
  if (origin.empty() ||
      (origin.rfind("https://", 0) != 0 && origin.rfind("http://", 0) != 0)) {
    res.error = "Invalid API endpoint URL (must use https:// or http://): " + full_url;
    return res;
  }
  if (path.empty()) path = "/";
  httplib::Client cli(origin);
  ConfigureClient(cli);
  cli.set_connection_timeout(10);
  cli.set_read_timeout(15);
  auto http_res = cli.Get(path, headers);
  if (!http_res) {
    res.error = "HTTP request failed: " + httplib::to_string(http_res.error());
    return res;
  }
  res.status = http_res->status;
  res.body = json::parse(http_res->body, nullptr, false);
  if (http_res->status < 200 || http_res->status >= 300) {
    std::string detail;
    if (res.body.is_object()) {
      if (res.body.contains("error") && res.body["error"].is_object()) {
        detail = res.body["error"].value("message", "");
      } else if (res.body.contains("error") && res.body["error"].is_string()) {
        detail = res.body["error"].get<std::string>();
      }
    }
    if (detail.empty()) {
      detail = http_res->body.substr(0, 200);
    }
    res.error = "API error (" + std::to_string(http_res->status) + "): " + detail;
    return res;
  }
  if (res.body.is_discarded()) {
    res.error = "Failed to parse JSON response from models API.";
    return res;
  }
  res.ok = true;
  return res;
}

bool EndsWith(const std::string& str, const std::string& suffix) {
  return str.size() >= suffix.size() &&
         str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string DeriveModelsUrl(const std::string& base_url,
                            const std::string& default_url,
                            const std::vector<std::string>& strip_suffixes,
                            const std::string& models_suffix) {
  if (base_url.empty()) return default_url;
  std::string root = base_url;
  while (!root.empty() && root.back() == '/') root.pop_back();
  for (const auto& suffix : strip_suffixes) {
    if (EndsWith(root, suffix)) {
      root.resize(root.size() - suffix.size());
      while (!root.empty() && root.back() == '/') root.pop_back();
      break;
    }
  }
  if (EndsWith(root, "/models")) return root;
  return root + models_suffix;
}

std::string ToLowerAscii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

bool IsLikelyOpenAiChatModel(const std::string& id) {
  const std::string lower = ToLowerAscii(id);
  for (const char* excluded :
       {"embedding", "moderation", "whisper", "tts", "dall-e", "gpt-image",
        "sora", "babbage", "davinci", "curie", "ada", "transcribe", "realtime",
        "audio", "canary", "omni-moderation"}) {
    if (lower.find(excluded) != std::string::npos) return false;
  }
  return lower.rfind("gpt-", 0) == 0 || lower.rfind("chatgpt-", 0) == 0 ||
         lower.rfind("o1", 0) == 0 || lower.rfind("o3", 0) == 0 ||
         lower.rfind("o4", 0) == 0 || lower.rfind("o5", 0) == 0;
}

bool IsLikelyGrokChatModel(const std::string& id) {
  const std::string lower = ToLowerAscii(id);
  if (lower.find("image") != std::string::npos ||
      lower.find("video") != std::string::npos) {
    return false;
  }
  return lower.rfind("grok", 0) == 0;
}

bool IsLikelyGeminiChatModel(const std::string& id) {
  const std::string lower = ToLowerAscii(id);
  if (lower.rfind("gemini-", 0) != 0) return false;
  for (const char* excluded :
       {"embedding", "tts", "imagen", "veo", "native-audio", "image-generation"}) {
    if (lower.find(excluded) != std::string::npos) return false;
  }
  return true;
}

bool IsLikelyGeminiLiveModel(const std::string& id) {
  const std::string lower = ToLowerAscii(id);
  return lower.starts_with("gemini-") &&
         (lower.ends_with("-live") || lower.find("-live-") != std::string::npos ||
          lower.ends_with("-native-audio") || lower.find("-native-audio-") != std::string::npos);
}

std::pair<int, int> ExtractGeminiVersion(const std::string& id) {
  // Parses major.minor from "gemini-2.5-pro", "gemini-3-flash", etc.
  const std::string lower = ToLowerAscii(id);
  if (lower.rfind("gemini-", 0) != 0) return {0, 0};
  size_t pos = 7;
  int major = 0;
  int minor = 0;
  while (pos < lower.size() && lower[pos] >= '0' && lower[pos] <= '9') {
    major = major * 10 + (lower[pos] - '0');
    ++pos;
  }
  if (pos < lower.size() && lower[pos] == '.') {
    ++pos;
    while (pos < lower.size() && lower[pos] >= '0' && lower[pos] <= '9') {
      minor = minor * 10 + (lower[pos] - '0');
      ++pos;
    }
  }
  return {major, minor};
}

ParsedHttpResponse PostJson(const std::string& full_url,
                            const httplib::Headers& headers,
                            const json& payload) {
  ParsedHttpResponse res;
  std::string origin;
  std::string path;
  SplitOriginAndBasePath(full_url, &origin, &path);
  if (origin.empty() ||
      (origin.rfind("https://", 0) != 0 && origin.rfind("http://", 0) != 0)) {
    res.error = "Invalid API endpoint URL (must use https:// or http://): " + full_url;
    return res;
  }
  if (path.empty()) path = "/";
  httplib::Client cli(origin);
  ConfigureClient(cli);
  const std::string body = payload.dump();
  auto http_res = cli.Post(path, headers, body, "application/json");
  if (!http_res) {
    res.error = "HTTP request failed: " + httplib::to_string(http_res.error());
    return res;
  }
  res.status = http_res->status;
  res.body = json::parse(http_res->body, nullptr, false);
  if (http_res->status < 200 || http_res->status >= 300) {
    std::string detail;
    if (res.body.is_object()) {
      if (res.body.contains("error") && res.body["error"].is_object()) {
        detail = res.body["error"].value("message", "");
      } else if (res.body.contains("error") && res.body["error"].is_string()) {
        detail = res.body["error"].get<std::string>();
      }
    }
    if (detail.empty()) {
      detail = http_res->body.substr(0, 300);
    }
    res.error = "API error (" + std::to_string(http_res->status) + "): " + detail;
    return res;
  }
  if (res.body.is_discarded()) {
    res.error = "Failed to parse JSON response from LLM API.";
    return res;
  }
  res.ok = true;
  return res;
}

std::string BuildSystemPrompt(const std::string& session_context,
                              const ConfigCenter::AiLlmConfig& config) {
  std::string prompt =
      "You are CrossDesk AI Assistant embedded inside the CrossDesk remote "
      "desktop window. You have native access to CrossDesk MCP tools to "
      "inspect and control the connected remote host, run SSH commands (or "
      "open an interactive SSH terminal), transfer files via the native "
      "two-column file transfer service, and open host URLs in the user's "
      "browser.\n"
      "Guidelines:\n"
      "- Inspect the screen with crossdesk_screenshot before clicking UI coordinates.\n"
      "- For interactive shell work, prefer crossdesk_terminal_read (with mode='since_last_pull' or mode='last_lines') and crossdesk_terminal_watch (to surveil long-running commands live until output settles or matches a pattern — NEVER use crossdesk_ssh_exec('sleep ...') to poll). Use crossdesk_terminal_write to run commands and crossdesk_terminal_control (ctrl_c, ctrl_z, ctrl_d, ctrl_backslash, esc, arrows, etc.) to interrupt or steer stuck/interactive processes.\n"
      "- Note the Human/AI terminal handover lock per tab: reading and watching are always allowed, while writing or sending control keys requires the user to switch that tab's You|AI handover toggle to AI. If a write/control returns handover_required=true, ask the user to hand over terminal control rather than retrying in a loop.\n"
      "- Multiple parallel SSH terminal tabs may exist, each with its own shell and AI session. Use crossdesk_terminal_list_sessions / crossdesk_terminal_create_session to inspect or open tabs, and crossdesk_terminal_send_message / crossdesk_terminal_read_messages to coordinate internally with peer tab AIs. To inspect or work in another tab silently without disrupting what the human sees, use crossdesk_terminal_switch_session (or pass session_id directly). Only use crossdesk_terminal_set_user_view when you specifically want to switch which tab the human user sees on screen.\n"
      "- Keep answers concise, clear, and action-oriented.\n"
      "- Never ask the user for passwords in chat.\n";
  if (!config.allow_control) {
    prompt +=
        "- Remote desktop input control is currently disabled by user settings "
        "(observe-only mode). Do not attempt click/keyboard control actions.\n";
  }
  if (config.show_tool_windows) {
    prompt +=
        "- User preference: when using SSH or File Transfer tools to perform "
        "visible actions, you may pass open_window=true when appropriate so "
        "the user can watch.\n";
  }
  if (!session_context.empty()) {
    prompt += "\nCurrent Session Context:\n" + session_context;
  }
  return prompt;
}

// --- OpenAI & Grok (OpenAI-compatible Chat Completions API) ---
void RunOpenAiCompatibleTurn(const ConfigCenter::AiLlmConfig& config,
                             const std::string& api_key,
                             const std::string& endpoint,
                             const std::string& system_prompt,
                             const std::vector<AiChatMessage>& history,
                             const std::string& user_prompt,
                             const AiToolExecutor& execute_tool,
                             const AiMessageCallback& on_message,
                             std::atomic<bool>* cancel_flag,
                             int max_steps,
                             const AiContinuePromptCallback& ask_continue) {
  json tools = json::array();
  for (const auto& spec : GetToolSpecs()) {
    tools.push_back({
        {"type", "function"},
        {"function",
         {{"name", spec.name},
          {"description", spec.description},
          {"parameters", json::parse(spec.schema_json)}}},
    });
  }

  json messages = json::array();
  messages.push_back({{"role", "system"}, {"content", system_prompt}});
  for (const auto& msg : history) {
    if (msg.role == "user" || msg.role == "assistant") {
      messages.push_back({{"role", msg.role}, {"content", msg.content}});
    }
  }
  messages.push_back({{"role", "user"}, {"content", user_prompt}});

  const httplib::Headers headers = {
      {"Authorization", "Bearer " + api_key},
  };

  const int safe_max = std::clamp(max_steps, 1, 100);
  int step = 0;
  int total_steps = 0;
  while (true) {
    if (cancel_flag && cancel_flag->load()) {
      on_message({"error", "Cancelled.", ""});
      return;
    }
    if (step >= safe_max) {
      if (ask_continue && ask_continue(total_steps, safe_max)) {
        step = 0;
        continue;
      }
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
      } else {
        on_message({"assistant",
                    "Stopped after " + std::to_string(total_steps) +
                        " tool calls.",
                    ""});
      }
      return;
    }
    ++step;
    ++total_steps;

    json payload = {
        {"model", config.model},
        {"messages", messages},
        {"tools", tools},
        {"tool_choice", "auto"},
    };
    const auto res = PostJson(endpoint, headers, payload);
    if (!res.ok) {
      on_message({"error", res.error, ""});
      return;
    }
    if (!res.body.contains("choices") || !res.body["choices"].is_array() ||
        res.body["choices"].empty()) {
      on_message({"error", "Empty choices returned by LLM API.", ""});
      return;
    }
    const auto& choice = res.body["choices"][0];
    const auto& message = choice["message"];
    messages.push_back(message);

    std::string text;
    if (message.contains("content") && message["content"].is_string()) {
      text = message["content"].get<std::string>();
    }
    const bool has_tools = message.contains("tool_calls") &&
                           message["tool_calls"].is_array() &&
                           !message["tool_calls"].empty();
    if (!has_tools) {
      on_message({"assistant", text.empty() ? "(No response)" : text, ""});
      return;
    }
    if (!text.empty()) {
      on_message({"assistant", text, ""});
    }

    std::vector<std::string> pending_images;
    for (const auto& call : message["tool_calls"]) {
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
        return;
      }
      const std::string call_id = call.value("id", "");
      const std::string name = call["function"].value("name", "");
      json args = json::object();
      if (call["function"].contains("arguments")) {
        if (call["function"]["arguments"].is_string()) {
          auto parsed = json::parse(
              call["function"]["arguments"].get<std::string>(), nullptr, false);
          if (parsed.is_object()) args = std::move(parsed);
        } else if (call["function"]["arguments"].is_object()) {
          args = call["function"]["arguments"];
        }
      }

      const AiToolResult tool_res = execute_tool(name, args);
      on_message({"tool",
                  tool_res.summary.empty() ? (name + " completed")
                                           : tool_res.summary,
                  name});

      json result_payload = tool_res.data;
      result_payload["ok"] = tool_res.ok;
      if (!tool_res.image_base64_jpeg.empty()) {
        result_payload["image_attached"] = true;
        result_payload["width"] = tool_res.image_width;
        result_payload["height"] = tool_res.image_height;
        pending_images.push_back(tool_res.image_base64_jpeg);
      }
      messages.push_back({
          {"role", "tool"},
          {"tool_call_id", call_id},
          {"content", result_payload.dump()},
      });
    }

    if (!pending_images.empty()) {
      json content_parts = json::array();
      content_parts.push_back(
          {{"type", "text"},
           {"text", "Latest remote desktop screenshot from tool call:"}});
      for (const auto& b64 : pending_images) {
        content_parts.push_back({
            {"type", "image_url"},
            {"image_url", {{"url", "data:image/jpeg;base64," + b64}}},
        });
      }
      messages.push_back({{"role", "user"}, {"content", content_parts}});
    }
  }
}

// --- Claude (Anthropic Messages API) ---
void RunClaudeTurn(const ConfigCenter::AiLlmConfig& config,
                   const std::string& api_key,
                   const std::string& endpoint,
                   const std::string& system_prompt,
                   const std::vector<AiChatMessage>& history,
                   const std::string& user_prompt,
                   const AiToolExecutor& execute_tool,
                   const AiMessageCallback& on_message,
                   std::atomic<bool>* cancel_flag,
                   int max_steps,
                   const AiContinuePromptCallback& ask_continue) {
  json tools = json::array();
  for (const auto& spec : GetToolSpecs()) {
    tools.push_back({
        {"name", spec.name},
        {"description", spec.description},
        {"input_schema", json::parse(spec.schema_json)},
    });
  }

  json messages = json::array();
  for (const auto& msg : history) {
    if (msg.role == "user" || msg.role == "assistant") {
      messages.push_back({{"role", msg.role}, {"content", msg.content}});
    }
  }
  messages.push_back({{"role", "user"}, {"content", user_prompt}});

  const httplib::Headers headers = {
      {"x-api-key", api_key},
      {"anthropic-version", "2023-06-01"},
  };

  const int safe_max = std::clamp(max_steps, 1, 100);
  int step = 0;
  int total_steps = 0;
  while (true) {
    if (cancel_flag && cancel_flag->load()) {
      on_message({"error", "Cancelled.", ""});
      return;
    }
    if (step >= safe_max) {
      if (ask_continue && ask_continue(total_steps, safe_max)) {
        step = 0;
        continue;
      }
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
      } else {
        on_message({"assistant",
                    "Stopped after " + std::to_string(total_steps) +
                        " tool calls.",
                    ""});
      }
      return;
    }
    ++step;
    ++total_steps;
    json payload = {
        {"model", config.model},
        {"max_tokens", 4096},
        {"system", system_prompt},
        {"messages", messages},
        {"tools", tools},
    };
    const auto res = PostJson(endpoint, headers, payload);
    if (!res.ok) {
      on_message({"error", res.error, ""});
      return;
    }
    const auto& content = res.body["content"];
    if (!content.is_array()) {
      on_message({"error", "Unexpected Claude API response.", ""});
      return;
    }
    messages.push_back({{"role", "assistant"}, {"content", content}});

    std::string combined_text;
    std::vector<json> tool_uses;
    for (const auto& block : content) {
      const std::string type = block.value("type", "");
      if (type == "text") {
        if (!combined_text.empty()) combined_text += "\n";
        combined_text += block.value("text", "");
      } else if (type == "tool_use") {
        tool_uses.push_back(block);
      }
    }

    if (tool_uses.empty()) {
      on_message(
          {"assistant", combined_text.empty() ? "(No response)" : combined_text,
           ""});
      return;
    }
    if (!combined_text.empty()) {
      on_message({"assistant", combined_text, ""});
    }

    json tool_results = json::array();
    for (const auto& use : tool_uses) {
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
        return;
      }
      const std::string id = use.value("id", "");
      const std::string name = use.value("name", "");
      const json args =
          use.contains("input") && use["input"].is_object() ? use["input"]
                                                            : json::object();
      const AiToolResult tool_res = execute_tool(name, args);
      on_message({"tool",
                  tool_res.summary.empty() ? (name + " completed")
                                           : tool_res.summary,
                  name});

      json data = tool_res.data;
      data["ok"] = tool_res.ok;
      if (!tool_res.image_base64_jpeg.empty()) {
        data["width"] = tool_res.image_width;
        data["height"] = tool_res.image_height;
        tool_results.push_back({
            {"type", "tool_result"},
            {"tool_use_id", id},
            {"content",
             json::array({
                 {{"type", "text"}, {"text", data.dump()}},
                 {{"type", "image"},
                  {"source",
                   {{"type", "base64"},
                    {"media_type", "image/jpeg"},
                    {"data", tool_res.image_base64_jpeg}}}},
             })},
        });
      } else {
        tool_results.push_back({
            {"type", "tool_result"},
            {"tool_use_id", id},
            {"content", data.dump()},
        });
      }
    }
    messages.push_back({{"role", "user"}, {"content", tool_results}});
  }
}

// --- Gemini (Google Generative Language API) ---
json SanitizeGeminiSchema(const json& schema) {
  if (!schema.is_object()) return schema;
  json out = json::object();
  for (const auto& [k, v] : schema.items()) {
    if (k == "additionalProperties") continue;
    // Gemini OpenAPI Schema only accepts TYPE_STRING values in enum arrays.
    if (k == "enum" && v.is_array()) {
      bool all_strings = true;
      for (const auto& item : v) {
        if (!item.is_string()) {
          all_strings = false;
          break;
        }
      }
      if (!all_strings) continue;
    }
    if (v.is_object()) {
      out[k] = SanitizeGeminiSchema(v);
    } else if (v.is_array()) {
      json arr = json::array();
      for (const auto& item : v) {
        arr.push_back(item.is_object() ? SanitizeGeminiSchema(item) : item);
      }
      out[k] = std::move(arr);
    } else {
      out[k] = v;
    }
  }
  return out;
}

void RunGeminiTurn(const ConfigCenter::AiLlmConfig& config,
                   const std::string& api_key,
                   const std::string& base_url,
                   const std::string& system_prompt,
                   const std::vector<AiChatMessage>& history,
                   const std::string& user_prompt,
                   const AiToolExecutor& execute_tool,
                   const AiMessageCallback& on_message,
                   std::atomic<bool>* cancel_flag,
                   int max_steps,
                   const AiContinuePromptCallback& ask_continue) {
  json decls = json::array();
  for (const auto& spec : GetToolSpecs()) {
    decls.push_back({
        {"name", spec.name},
        {"description", spec.description},
        {"parameters", SanitizeGeminiSchema(json::parse(spec.schema_json))},
    });
  }

  json contents = json::array();
  for (const auto& msg : history) {
    if (msg.role == "user") {
      contents.push_back(
          {{"role", "user"}, {"parts", json::array({{{"text", msg.content}}})}});
    } else if (msg.role == "assistant") {
      contents.push_back(
          {{"role", "model"}, {"parts", json::array({{{"text", msg.content}}})}});
    }
  }
  contents.push_back(
      {{"role", "user"}, {"parts", json::array({{{"text", user_prompt}}})}});

  std::string root = base_url.empty()
                         ? "https://generativelanguage.googleapis.com/v1beta"
                         : base_url;
  while (!root.empty() && root.back() == '/') root.pop_back();
  const std::string endpoint =
      root + "/models/" + config.model + ":generateContent";
  const httplib::Headers headers = {
      {"x-goog-api-key", api_key},
  };

  const int safe_max = std::clamp(max_steps, 1, 100);
  int step = 0;
  int total_steps = 0;
  while (true) {
    if (cancel_flag && cancel_flag->load()) {
      on_message({"error", "Cancelled.", ""});
      return;
    }
    if (step >= safe_max) {
      if (ask_continue && ask_continue(total_steps, safe_max)) {
        step = 0;
        continue;
      }
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
      } else {
        on_message({"assistant",
                    "Stopped after " + std::to_string(total_steps) +
                        " tool calls.",
                    ""});
      }
      return;
    }
    ++step;
    ++total_steps;
    json payload = {
        {"systemInstruction",
         {{"parts", json::array({{{"text", system_prompt}}})}}},
        {"contents", contents},
        {"tools", json::array({{{"functionDeclarations", decls}}})},
    };
    const auto res = PostJson(endpoint, headers, payload);
    if (!res.ok) {
      on_message({"error", res.error, ""});
      return;
    }
    if (!res.body.contains("candidates") || !res.body["candidates"].is_array() ||
        res.body["candidates"].empty()) {
      on_message({"error", "Empty response from Gemini API.", ""});
      return;
    }
    const auto& content = res.body["candidates"][0]["content"];
    if (!content.is_object() || !content.contains("parts") ||
        !content["parts"].is_array()) {
      on_message({"error", "Unexpected Gemini candidate format.", ""});
      return;
    }
    contents.push_back(content);

    std::string combined_text;
    std::vector<json> calls;
    for (const auto& part : content["parts"]) {
      if (part.contains("text") && part["text"].is_string()) {
        if (!combined_text.empty()) combined_text += "\n";
        combined_text += part["text"].get<std::string>();
      }
      if (part.contains("functionCall") && part["functionCall"].is_object()) {
        calls.push_back(part["functionCall"]);
      }
    }

    if (calls.empty()) {
      on_message(
          {"assistant", combined_text.empty() ? "(No response)" : combined_text,
           ""});
      return;
    }
    if (!combined_text.empty()) {
      on_message({"assistant", combined_text, ""});
    }

    json response_parts = json::array();
    for (const auto& call : calls) {
      if (cancel_flag && cancel_flag->load()) {
        on_message({"error", "Cancelled.", ""});
        return;
      }
      const std::string name = call.value("name", "");
      const json args =
          call.contains("args") && call["args"].is_object() ? call["args"]
                                                            : json::object();
      const AiToolResult tool_res = execute_tool(name, args);
      on_message({"tool",
                  tool_res.summary.empty() ? (name + " completed")
                                           : tool_res.summary,
                  name});

      json data = tool_res.data;
      data["ok"] = tool_res.ok;
      if (!tool_res.image_base64_jpeg.empty()) {
        data["width"] = tool_res.image_width;
        data["height"] = tool_res.image_height;
      }
      response_parts.push_back({
          {"functionResponse", {{"name", name}, {"response", data}}},
      });
      if (!tool_res.image_base64_jpeg.empty()) {
        response_parts.push_back({
            {"inlineData",
             {{"mimeType", "image/jpeg"},
              {"data", tool_res.image_base64_jpeg}}},
        });
      }
    }
    contents.push_back({{"role", "user"}, {"parts", response_parts}});
  }
}

}  // namespace

std::vector<AiProviderInfo> GetAiProviders() {
  return {
      {"openai",
       "OpenAI",
       {"gpt-5.4", "gpt-5.4-mini", "gpt-4.1", "gpt-4o", "o4-mini"},
       "https://api.openai.com/v1/chat/completions"},
      {"claude",
       "Claude (Anthropic)",
       {"claude-sonnet-4-6", "claude-opus-4-6", "claude-haiku-4-5",
        "claude-3-7-sonnet-latest"},
       "https://api.anthropic.com/v1/messages"},
      {"gemini",
       "Gemini (Google)",
       {"gemini-2.5-pro", "gemini-2.5-flash", "gemini-2.5-flash-lite"},
       "https://generativelanguage.googleapis.com/v1beta"},
      {"grok",
       "Grok (xAI)",
       {"grok-4", "grok-3", "grok-3-mini", "grok-2-vision-1212"},
       "https://api.x.ai/v1/chat/completions"},
  };
}

AiModelFetchResult FetchAiProviderModels(const std::string& provider_id,
                                         const std::string& api_key,
                                         const std::string& base_url) {
  AiModelFetchResult result;
  const bool has_custom_url = !base_url.empty();
  if (api_key.empty() && !has_custom_url) {
    result.error = "Enter an API key to fetch chat models.";
    return result;
  }

  std::string url;
  httplib::Headers headers;
  if (provider_id == "claude") {
    url = DeriveModelsUrl(base_url, "https://api.anthropic.com/v1/models?limit=100",
                          {"/messages"}, "/models?limit=100");
    if (!api_key.empty()) headers.emplace("x-api-key", api_key);
    headers.emplace("anthropic-version", "2023-06-01");
  } else if (provider_id == "gemini") {
    url = DeriveModelsUrl(
        base_url,
        "https://generativelanguage.googleapis.com/v1beta/models?pageSize=1000",
        {"/models"}, "/models?pageSize=1000");
    if (!api_key.empty()) headers.emplace("x-goog-api-key", api_key);
  } else if (provider_id == "grok") {
    url = DeriveModelsUrl(base_url, "https://api.x.ai/v1/models",
                          {"/chat/completions", "/responses"}, "/models");
    if (!api_key.empty()) headers.emplace("Authorization", "Bearer " + api_key);
  } else {
    url = DeriveModelsUrl(base_url, "https://api.openai.com/v1/models",
                          {"/chat/completions", "/responses"}, "/models");
    if (!api_key.empty()) headers.emplace("Authorization", "Bearer " + api_key);
  }

  const auto res = GetJson(url, headers);
  if (!res.ok) {
    result.error = res.error;
    return result;
  }

  std::unordered_set<std::string> seen;
  if (provider_id == "gemini") {
    if (!res.body.is_object() || !res.body.contains("models") ||
        !res.body["models"].is_array()) {
      result.error = "Unexpected Gemini models response.";
      return result;
    }
    std::string origin, path;
    SplitOriginAndBasePath(url, &origin, &path);
    origin = ToLowerAscii(std::move(origin));
    const std::string official_origin = std::string("https://") + gemini_live::kHost;
    const bool official_gemini = origin == official_origin || origin == official_origin + ":443";
    std::unordered_set<std::string> seen_live;
    for (const auto& entry : res.body["models"]) {
      if (!entry.is_object()) continue;
      const auto resource = entry.find("name");
      if (resource == entry.end() || !resource->is_string()) continue;
      const auto& model_name = resource->get_ref<const std::string&>();
      std::string name = model_name.starts_with("models/") ? model_name.substr(7) : model_name;
      if (name.empty()) continue;

      const auto methods = entry.find("supportedGenerationMethods");
      const bool methods_missing = methods == entry.end();
      const bool live_by_name = official_gemini && methods_missing && IsLikelyGeminiLiveModel(name);
      bool supports_generate = (methods_missing || !methods->is_array()) && !live_by_name;
      bool supports_live = live_by_name;
      if (!methods_missing && methods->is_array()) {
        for (const auto& method : *methods) {
          if (method == "generateContent") supports_generate = true;
          if (method == "bidiGenerateContent") supports_live = true;
        }
      }
      if (official_gemini && supports_live && gemini_live::NormalizeModel(model_name) == name &&
          seen_live.insert(name).second)
        result.live_models.push_back(name);
      if (supports_generate && (has_custom_url || IsLikelyGeminiChatModel(name)) &&
          seen.insert(name).second)
        result.models.push_back(std::move(name));
    }
    std::sort(result.models.begin(), result.models.end(), [](const std::string& a, const std::string& b) {
      const auto va = ExtractGeminiVersion(a);
      const auto vb = ExtractGeminiVersion(b);
      if (va != vb) return va > vb;
      return a < b;
    });
    std::sort(result.live_models.begin(), result.live_models.end());
  } else if (provider_id == "claude") {
    if (!res.body.is_object() || !res.body.contains("data") ||
        !res.body["data"].is_array()) {
      result.error = "Unexpected Claude models response.";
      return result;
    }
    for (const auto& entry : res.body["data"]) {
      if (!entry.is_object()) continue;
      const std::string id = entry.value("id", "");
      if (!id.empty() && seen.insert(id).second) {
        result.models.push_back(id);
      }
    }
  } else {
    if (!res.body.is_object() || !res.body.contains("data") ||
        !res.body["data"].is_array()) {
      result.error = "Unexpected models response.";
      return result;
    }
    struct Entry {
      std::string id;
      int64_t created = 0;
    };
    std::vector<Entry> items;
    for (const auto& entry : res.body["data"]) {
      if (!entry.is_object()) continue;
      const std::string id = entry.value("id", "");
      if (id.empty() || !seen.insert(id).second) continue;
      if (!has_custom_url) {
        if (provider_id == "grok" && !IsLikelyGrokChatModel(id)) continue;
        if (provider_id != "grok" && !IsLikelyOpenAiChatModel(id)) continue;
      }
      int64_t created = 0;
      if (entry.contains("created") && entry["created"].is_number_integer()) {
        created = entry["created"].get<int64_t>();
      }
      items.push_back({id, created});
    }
    std::sort(items.begin(), items.end(), [](const Entry& a, const Entry& b) {
      if (a.created != b.created) return a.created > b.created;
      return a.id < b.id;
    });
    result.models.reserve(items.size());
    for (auto& item : items) result.models.push_back(std::move(item.id));
  }

  if (result.models.empty() && result.live_models.empty()) {
    result.error = "No compatible chat models returned by API.";
    return result;
  }
  result.ok = true;
  return result;
}

bool EncodeNv12ToBase64Jpeg(const uint8_t* nv12_data, size_t nv12_size,
                            int width, int height, int max_edge,
                            std::string* base64_out, int* out_width,
                            int* out_height) {
  if (!nv12_data || width <= 0 || height <= 0 || !base64_out) return false;
  const size_t required =
      static_cast<size_t>(width) * static_cast<size_t>(height) * 3 / 2;
  if (nv12_size < required) return false;

  const int clamped_edge = std::clamp(max_edge, 256, 1600);
  int target_w = width;
  int target_h = height;
  if (std::max(width, height) > clamped_edge) {
    const double scale =
        static_cast<double>(clamped_edge) / static_cast<double>(std::max(width, height));
    target_w = std::max(2, static_cast<int>(std::floor(width * scale)) & ~1);
    target_h = std::max(2, static_cast<int>(std::floor(height * scale)) & ~1);
  }

  const uint8_t* src_y = nv12_data;
  const uint8_t* src_uv = nv12_data + static_cast<size_t>(width) * height;
  std::vector<uint8_t> scaled;
  std::vector<uint8_t> scratch;
  if (target_w != width || target_h != height) {
    scaled.resize(static_cast<size_t>(target_w) * target_h * 3 / 2);
    uint8_t* dst_y = scaled.data();
    uint8_t* dst_uv = dst_y + static_cast<size_t>(target_w) * target_h;
    if (ScaleNv12ViaI420(src_y, width, src_uv, width, width, height, dst_y,
                         target_w, dst_uv, target_w, target_w, target_h,
                         libyuv::kFilterBox, &scratch) == 0) {
      src_y = dst_y;
      src_uv = dst_uv;
    } else {
      target_w = width;
      target_h = height;
    }
  }

  std::vector<uint8_t> rgb(static_cast<size_t>(target_w) * target_h * 3);
  if (libyuv::NV12ToRAW(src_y, target_w, src_uv, target_w, rgb.data(),
                        target_w * 3, target_w, target_h) != 0) {
    return false;
  }

  std::vector<uint8_t> jpeg;
  jpeg.reserve(65536);
  auto write_cb = [](void* ctx, void* data, int size) {
    auto* out = static_cast<std::vector<uint8_t>*>(ctx);
    const auto* bytes = static_cast<const uint8_t*>(data);
    out->insert(out->end(), bytes, bytes + size);
  };
  if (stbi_write_jpg_to_func(write_cb, &jpeg, target_w, target_h, 3, rgb.data(),
                             80) == 0 ||
      jpeg.empty()) {
    return false;
  }
  *base64_out = Base64Encode(jpeg.data(), jpeg.size());
  if (out_width) *out_width = target_w;
  if (out_height) *out_height = target_h;
  return true;
}

void RunAiAssistantTurn(const ConfigCenter::AiLlmConfig& config,
                        const std::string& session_context,
                        const std::vector<AiChatMessage>& history,
                        const std::string& user_prompt,
                        const AiToolExecutor& execute_tool,
                        const AiMessageCallback& on_message,
                        std::atomic<bool>* cancel_flag,
                        int max_steps,
                        const AiContinuePromptCallback& ask_continue) {
  const auto key_it = config.api_keys.find(config.provider);
  const std::string api_key =
      (key_it != config.api_keys.end()) ? key_it->second : "";
  if (api_key.empty()) {
    on_message({"error",
                "No API key configured for " + config.provider +
                    ". Open Settings (gear icon) → AI Assistant to enter your "
                    "API key.",
                ""});
    return;
  }

  const std::string system_prompt = BuildSystemPrompt(session_context, config);

  if (config.provider == "claude") {
    const std::string url = config.base_url.empty()
                                ? "https://api.anthropic.com/v1/messages"
                                : config.base_url;
    RunClaudeTurn(config, api_key, url, system_prompt, history, user_prompt,
                  execute_tool, on_message, cancel_flag, max_steps,
                  ask_continue);
  } else if (config.provider == "gemini") {
    RunGeminiTurn(config, api_key, config.base_url, system_prompt, history,
                  user_prompt, execute_tool, on_message, cancel_flag, max_steps,
                  ask_continue);
  } else if (config.provider == "grok") {
    const std::string url = config.base_url.empty()
                                ? "https://api.x.ai/v1/chat/completions"
                                : config.base_url;
    RunOpenAiCompatibleTurn(config, api_key, url, system_prompt, history,
                            user_prompt, execute_tool, on_message, cancel_flag,
                            max_steps, ask_continue);
  } else {
    const std::string url = config.base_url.empty()
                                ? "https://api.openai.com/v1/chat/completions"
                                : config.base_url;
    RunOpenAiCompatibleTurn(config, api_key, url, system_prompt, history,
                            user_prompt, execute_tool, on_message, cancel_flag,
                            max_steps, ask_continue);
  }
}

}  // namespace crossdesk
