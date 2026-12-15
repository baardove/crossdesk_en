#include "support_mode.h"

#include "gui/features/settings/display_name.h"

#include <httplib.h>
#include <openssl/rand.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <sstream>

#include <protocol_version.h>

namespace crossdesk {
namespace {

bool ValidQueueType(std::string_view type) {
  return type == "general" || type == "software" || type == "hardware" || type == "network";
}

std::string ReadQueueType(const nlohmann::json& item, std::string fallback = "general") {
  if (!item.is_object()) return fallback;
  const auto value = item.find("queue_type");
  if (value == item.end() || !value->is_string()) return fallback;
  auto type = value->get<std::string>();
  return ValidQueueType(type) ? type : fallback;
}

std::string TrimAscii(std::string_view input) {
  size_t start = 0;
  while (start < input.size() &&
         std::isspace(static_cast<unsigned char>(input[start]))) {
    ++start;
  }
  size_t end = input.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(input[end - 1]))) {
    --end;
  }
  return std::string(input.substr(start, end - start));
}

bool ParsePortValue(std::string_view text, int& port_out) {
  const auto trimmed = TrimAscii(text);
  if (trimmed.empty()) return false;
  int value = 0;
  const auto res =
      std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), value);
  if (res.ec != std::errc{} || res.ptr != trimmed.data() + trimmed.size()) {
    return false;
  }
  if (value < 1 || value > 65535) return false;
  port_out = value;
  return true;
}

void ConfigureHttpClient(httplib::Client& cli, int timeout_sec) {
  cli.set_connection_timeout(timeout_sec);
  cli.set_read_timeout(timeout_sec);
  cli.set_write_timeout(timeout_sec);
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

httplib::Headers BuildHeaders(const std::string& token, bool json_body) {
  httplib::Headers headers;
  if (!token.empty()) {
    headers.emplace("Authorization", "Bearer " + token);
  }
  if (json_body) {
    headers.emplace("Content-Type", "application/json");
  }
  return headers;
}

std::string NewSupportRequestId() {
  unsigned char bytes[32];
  if (RAND_bytes(bytes, sizeof(bytes)) != 1) return {};
  constexpr char kHex[] = "0123456789abcdef";
  std::string id;
  id.reserve(2 * sizeof(bytes));
  for (const auto byte : bytes) {
    id.push_back(kHex[byte >> 4]);
    id.push_back(kHex[byte & 15]);
  }
  return id;
}

bool ReadFileToString(const std::filesystem::path& path, std::string& out) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec) || ec) return false;
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  std::ostringstream buffer;
  buffer << file.rdbuf();
  out = buffer.str();
  return !out.empty();
}

bool ReadCliOptionValue(int& index, int argc, char* argv[],
                        std::string_view flag, std::string& value_out) {
  if (!argv[index]) return false;
  const std::string_view arg(argv[index]);
  if (arg == flag) {
    if (index + 1 < argc && argv[index + 1]) {
      value_out = argv[++index];
      return true;
    }
    return false;
  }
  if (arg.size() > flag.size() && arg.rfind(flag, 0) == 0 &&
      arg[flag.size()] == '=') {
    value_out = std::string(arg.substr(flag.size() + 1));
    return true;
  }
  return false;
}

}  // namespace

std::string_view SupportQueueTypeLabel(std::string_view type) {
  if (type == "general") return "General";
  if (type == "software") return "Software";
  if (type == "hardware") return "Hardware";
  if (type == "network") return "Network";
  return {};
}

bool HasSupportCliFlag(int argc, char* argv[]) {
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    if (std::strcmp(argv[i], "--support") == 0 ||
        std::strncmp(argv[i], "--support-", 10) == 0) {
      return true;
    }
  }
  return false;
}

bool ParseSupportGatewayEndpoint(const std::string& raw, std::string& host,
                                 int& port) {
  std::string trimmed = TrimAscii(raw);
  if (trimmed.empty()) return false;

  if (trimmed.front() == '[') {
    const auto close = trimmed.find(']');
    if (close == std::string::npos || close <= 1) return false;
    host = trimmed.substr(1, close - 1);
    if (close + 1 < trimmed.size()) {
      if (trimmed[close + 1] != ':') return false;
      return ParsePortValue(trimmed.substr(close + 2), port);
    }
    return true;
  }

  // Keep https:// or wss:// URLs intact if user provided a signaling URL,
  // unless an unbracketed host:port is passed.
  const auto scheme_pos = trimmed.find("://");
  if (scheme_pos != std::string::npos) {
    host = trimmed;
    return true;
  }

  const auto first_colon = trimmed.find(':');
  const auto last_colon = trimmed.rfind(':');
  if (first_colon != std::string::npos && first_colon == last_colon) {
    int parsed_port = 0;
    if (!ParsePortValue(trimmed.substr(last_colon + 1), parsed_port)) {
      return false;
    }
    host = TrimAscii(trimmed.substr(0, last_colon));
    if (host.empty()) return false;
    port = parsed_port;
    return true;
  }

  host = trimmed;
  return true;
}

static bool ParseSupportConfigJsonImpl(const std::string& json_text,
                                       SupportConfig& config, bool dedicated) {
  const auto parsed = nlohmann::json::parse(json_text, nullptr, false);
  if (!parsed.is_object()) return false;
  if (dedicated) {
    if ((parsed.contains("enabled") && parsed["enabled"] != true) ||
        !parsed.contains("gateway_host") || !parsed["gateway_host"].is_string() ||
        !parsed.contains("gateway_port") || !parsed["gateway_port"].is_number_integer() ||
        parsed["gateway_port"] < 1 || parsed["gateway_port"] > 65535 ||
        !parsed.contains("self_hosted") || parsed["self_hosted"] != true) {
      config.configuration_error = "Configure a private Support gateway with a valid host and port.";
      return false;
    }
  }

  if (parsed.contains("enabled") && parsed["enabled"].is_boolean()) {
    config.enabled = parsed["enabled"].get<bool>();
  } else {
    // Presence of a valid support.json sidecar with gateway/call_home enables it.
    config.enabled = true;
  }
  if (parsed.contains("lock_gateway") && parsed["lock_gateway"].is_boolean()) {
    config.lock_gateway = parsed["lock_gateway"].get<bool>();
  }
  if (parsed.contains("require_host_approval") &&
      parsed["require_host_approval"].is_boolean()) {
    config.require_host_approval = parsed["require_host_approval"].get<bool>();
  }
  if (parsed.contains("title") && parsed["title"].is_string()) {
    const auto val = TrimAscii(parsed["title"].get<std::string>());
    if (!val.empty()) config.title = val;
  }
  if (parsed.contains("subtitle") && parsed["subtitle"].is_string()) {
    config.subtitle = TrimAscii(parsed["subtitle"].get<std::string>());
  }
  if (parsed.contains("gateway_host") && parsed["gateway_host"].is_string()) {
    config.gateway_host = TrimAscii(parsed["gateway_host"].get<std::string>());
  }
  if (parsed.contains("gateway_port") &&
      parsed["gateway_port"].is_number_integer()) {
    const int p = parsed["gateway_port"].get<int>();
    if (p >= 1 && p <= 65535) config.gateway_port = p;
  }
  if (parsed.contains("self_hosted") && parsed["self_hosted"].is_boolean()) {
    config.self_hosted = parsed["self_hosted"].get<bool>();
  } else if (!config.gateway_host.empty()) {
    config.self_hosted = true;
  }
  if (parsed.contains("call_home_url") && parsed["call_home_url"].is_string()) {
    config.call_home_url =
        TrimAscii(parsed["call_home_url"].get<std::string>());
  }
  if (parsed.contains("call_home_token") &&
      parsed["call_home_token"].is_string()) {
    config.call_home_token =
        TrimAscii(parsed["call_home_token"].get<std::string>());
  }
  if (parsed.contains("default_note") && parsed["default_note"].is_string()) {
    config.default_note = TrimAscii(parsed["default_note"].get<std::string>());
  }
  if (parsed.contains("call_home_interval_sec") &&
      parsed["call_home_interval_sec"].is_number_integer()) {
    config.call_home_interval_sec =
        std::clamp(parsed["call_home_interval_sec"].get<int>(), 5, 60);
  }
  return true;
}

bool ParseSupportConfigJson(const std::string& json_text,
                            SupportConfig& config) {
  return ParseSupportConfigJsonImpl(json_text, config, false);
}

SupportConfig LoadSupportConfig(int argc, char* argv[],
                                const std::filesystem::path& exe_dir) {
  SupportConfig config;
#if defined(CROSSDESK_SUPPORT_ONLY) && CROSSDESK_SUPPORT_ONLY
  config.dedicated = true;
#endif

  std::filesystem::path explicit_config;
#if !defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY
  for (int i = 1; i < argc; ++i) {
    std::string value;
    if (ReadCliOptionValue(i, argc, argv, "--support-config", value)) {
      explicit_config = value;
      break;
    }
  }

#else
  (void)argc;
  (void)argv;
#endif

  std::vector<std::filesystem::path> candidates;
  if (!explicit_config.empty()) {
    candidates.push_back(explicit_config);
  } else if (!exe_dir.empty()) {
    candidates.push_back(exe_dir / ".." / "Resources" / "support.json");
    candidates.push_back(exe_dir / "support.json");
  }

  for (const auto& candidate : candidates) {
    std::error_code error;
    if (!std::filesystem::exists(candidate, error) && !error) continue;
    std::string contents;
    if ((!ReadFileToString(candidate, contents) ||
         !ParseSupportConfigJsonImpl(contents, config, config.dedicated)) &&
        config.configuration_error.empty())
      config.configuration_error = "The support configuration could not be read.";
    break;
  }

#if !defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) continue;
    const std::string arg = argv[i];
    std::string value;
    if (arg == "--support") {
      config.enabled = true;
    } else if (ReadCliOptionValue(i, argc, argv, "--support-gateway", value)) {
      std::string host;
      int port = config.gateway_port;
      if (ParseSupportGatewayEndpoint(value, host, port)) {
        config.gateway_host = host;
        config.gateway_port = port;
        config.self_hosted = true;
        config.enabled = true;
      }
    } else if (ReadCliOptionValue(i, argc, argv, "--support-call-home", value)) {
      config.call_home_url = TrimAscii(value);
      config.enabled = true;
    } else if (ReadCliOptionValue(i, argc, argv, "--support-token", value)) {
      config.call_home_token = TrimAscii(value);
    } else if (ReadCliOptionValue(i, argc, argv, "--support-title", value)) {
      const auto title = TrimAscii(value);
      if (!title.empty()) config.title = title;
      config.enabled = true;
    } else if (ReadCliOptionValue(i, argc, argv, "--support-note", value)) {
      config.default_note = TrimAscii(value);
      config.enabled = true;
    } else if (ReadCliOptionValue(i, argc, argv, "--support-config", value)) {
      config.enabled = true;
    }
  }

#else
  config.enabled = true;
  config.lock_gateway = true;
  if (config.configuration_error.empty() &&
      (config.gateway_host.empty() || !config.self_hosted))
    config.configuration_error = "Configure a private Support gateway with a valid host and port.";
#endif

  std::string origin, base_path;
  if (!config.call_home_url.empty() && !SplitCallHomeUrl(config.call_home_url, origin, base_path)) {
    config.configuration_error = "Configure an HTTPS help queue. Loopback HTTP is also supported.";
    config.call_home_url.clear();
  }
  if (config.call_home_token.find_first_of("\r\n") != std::string::npos) {
    config.configuration_error = "The help queue token is invalid.";
    config.call_home_url.clear();
    config.call_home_token.clear();
  }

  if (config.dedicated && config.configuration_error.empty()) {
    if (config.call_home_url.compare(0, 8, "https://") != 0) {
      config.configuration_error = "Configure an HTTPS Support help queue.";
    } else if (config.call_home_token.empty()) {
      config.configuration_error = "Add the check-in-only credential to the Support profile.";
    }
  }

  if (config.enabled) {
    // Support Mode always enforces explicit host approval before sharing screen/input.
    config.require_host_approval = true;
  }
  config.call_home_interval_sec = std::clamp(config.call_home_interval_sec, 5, 60);
  return config;
}

bool SplitCallHomeUrl(const std::string& full_url, std::string& origin_out,
                      std::string& base_path_out) {
  origin_out.clear();
  base_path_out.clear();
  const auto trimmed = TrimAscii(full_url);
  if (trimmed.rfind("https://", 0) != 0 && trimmed.rfind("http://", 0) != 0) {
    return false;
  }
  const auto authority_start = trimmed.find("://") + 3;
  const auto path_pos = trimmed.find('/', authority_start);
  const auto authority = std::string_view(trimmed).substr(
      authority_start, path_pos == std::string::npos ? path_pos : path_pos - authority_start);
  if (authority.empty() || trimmed.find_first_of("?#\\") != std::string::npos ||
      authority.find('@') != std::string_view::npos ||
      std::any_of(trimmed.begin(), trimmed.end(), [](unsigned char c) {
        return std::isspace(c) || std::iscntrl(c);
      })) return false;

  const auto port_separator = authority.front() == '['
      ? authority.find(':', authority.find(']')) : authority.find(':');
  const auto host = authority.substr(0, port_separator);
  if (host.empty() || (authority.front() == '[' && host.back() != ']')) return false;
  int port = 0;
  if (port_separator != std::string_view::npos &&
      !ParsePortValue(authority.substr(port_separator + 1), port)) return false;
  if (trimmed.rfind("http://", 0) == 0 &&
      host != "127.0.0.1" && host != "[::1]") return false;

  origin_out = trimmed.substr(0, path_pos);
  if (path_pos != std::string::npos) base_path_out = trimmed.substr(path_pos);
  while (!base_path_out.empty() && base_path_out.back() == '/') base_path_out.pop_back();
  return true;
}

SupportCallHomeClient::~SupportCallHomeClient() { Stop(); }

void SupportCallHomeClient::StartHostBeacon(const SupportConfig& config,
                                            IdentityProvider identity_provider) {
  Stop();
  if (config.call_home_url.empty()) {
    std::lock_guard lock(mutex_);
    config_ = config;
    status_ = CallHomeStatus{CallHomeState::Disabled, "", "", 0};
    return;
  }
  {
    std::lock_guard lock(mutex_);
    request_id_ = NewSupportRequestId();
    if (request_id_.empty()) {
      status_ = {CallHomeState::Error, "Could not create a secure help request", "", 0};
      return;
    }
    config_ = config;
    identity_provider_ = std::move(identity_provider);
    if (note_.empty()) note_ = config.default_note;
    stop_requested_ = false;
    wake_requested_ = true;
    running_ = true;
    status_ = CallHomeStatus{CallHomeState::Connecting, "Calling home...", "", 0};
  }
  worker_ = std::thread(&SupportCallHomeClient::RunBeaconLoop, this);
}

void SupportCallHomeClient::Stop() {
  SupportConfig cfg;
  std::string device_id, request_id;
  {
    std::lock_guard lock(mutex_);
    if (!running_) return;
    stop_requested_ = true;
    cfg = config_;
    wake_cv_.notify_all();
  }
  if (worker_.joinable()) {
    worker_.join();
  }
  {
    std::lock_guard lock(mutex_);
    device_id = std::move(last_checked_in_device_id_);
    last_checked_in_device_id_.clear();
    identity_provider_ = {};
    request_id = std::move(request_id_);
    running_ = false;
    status_ = {};
  }
  if (!cfg.call_home_url.empty() && !device_id.empty() &&
      !DeleteRequest(cfg, device_id, request_id)) {
    std::lock_guard lock(mutex_);
    status_ = {CallHomeState::Error, "Could not remove the help request from the queue", "", 0};
  }
}

void SupportCallHomeClient::SetNote(const std::string& note) {
  std::lock_guard lock(mutex_);
  if (note_ == note) return;
  note_ = note;
  wake_requested_ = true;
  wake_cv_.notify_all();
}

void SupportCallHomeClient::TriggerNow() {
  std::lock_guard lock(mutex_);
  wake_requested_ = true;
  wake_cv_.notify_all();
}

CallHomeStatus SupportCallHomeClient::Status() const {
  std::lock_guard lock(mutex_);
  return status_;
}

std::string SupportCallHomeClient::BuildCheckinPayload(
    const SupportHostIdentity& identity, const std::string& note,
    bool require_approval) {
  nlohmann::json payload = {
      {"device_id", identity.device_id},
      {"password", identity.password},
      {"host_name", identity.host_name},
      {"user_name", SanitizeDisplayName(identity.user_name)},
      {"note", note},
      {"gateway_host", identity.gateway_host},
      {"gateway_port", identity.gateway_port},
      {"self_hosted", identity.self_hosted},
      {"platform", identity.platform},
      {"version", identity.version},
      {"protocol_version", protocol::kSupportCallHomeProtocolVersion},
      {"require_approval", require_approval},
  };
  if (identity.queue_type == "auto" || ValidQueueType(identity.queue_type)) payload["queue_type"] = identity.queue_type;
  return payload.dump();
}

CallHomeStatus SupportCallHomeClient::ParseCheckinResponse(
    const std::string& body, int64_t now_epoch) {
  const auto reply = nlohmann::json::parse(body, nullptr, false);
  const auto type = ReadQueueType(reply, "");
  const auto label = SupportQueueTypeLabel(type);
  if (label.empty())
    return {CallHomeState::Online, "You are in the queue.", "", now_epoch};

  std::string status = "You are in the queue: ";
  status += label;
  int position = 0;
  const auto value = reply.find("queue_position");
  if (value != reply.end() && value->is_number_integer()) {
    const auto number = value->get<uint64_t>();
    if (number > 0 && number <= std::numeric_limits<int>::max()) {
      position = static_cast<int>(number);
      status += " - you are number " + std::to_string(position) + " in the line";
    }
  }
  status += '.';
  return {CallHomeState::Online, std::move(status), "", now_epoch, type, position};
}

bool SupportCallHomeClient::ParseQueueResponse(
    const std::string& body, std::vector<SupportQueueEntry>& entries_out,
    std::string& error_out) {
  entries_out.clear();
  error_out.clear();
  const auto parsed = nlohmann::json::parse(body, nullptr, false);
  if (!parsed.is_object() || !parsed.contains("requests") ||
      !parsed["requests"].is_array()) {
    error_out = "Invalid support queue response";
    return false;
  }
  for (const auto& item : parsed["requests"]) {
    if (!item.is_object()) continue;
    try {
      SupportQueueEntry entry;
      entry.device_id = item.value("device_id", "");
      entry.password = item.value("password", "");
      entry.host_name = item.value("host_name", "");
      entry.user_name = SanitizeDisplayName(item.value("user_name", ""));
      entry.note = item.value("note", "");
      entry.gateway_host = item.value("gateway_host", "");
      const auto port = item.value("gateway_port", int64_t{9099});
      if (port < 1 || port > 65535) continue;
      entry.gateway_port = static_cast<int>(port);
      entry.self_hosted = item.value("self_hosted", false);
      entry.platform = item.value("platform", "");
      entry.version = item.value("version", "");
      entry.waiting_seconds = item.value("waiting_seconds", int64_t{0});
      entry.queue_type = ReadQueueType(item);
      entry.request_ref = item.value("request_ref", "");
      entry.launch_available = item.value("launch_available", false);
      entry.require_approval = item.value("require_approval", false);
      if (entry.device_id.size() != 9 ||
          entry.device_id.find_first_not_of("0123456789") != std::string::npos ||
          entry.waiting_seconds < 0) continue;
      entries_out.push_back(std::move(entry));
    } catch (const nlohmann::json::exception&) {
      continue;
    }
  }
  if (!parsed["requests"].empty() && entries_out.empty()) {
    error_out = "No valid support requests in the queue response";
    return false;
  }
  return true;
}

bool SupportCallHomeClient::FetchQueue(
    const std::string& url, const std::string& token,
    std::vector<SupportQueueEntry>& entries_out, std::string& error_out) {
  entries_out.clear();
  error_out.clear();
  std::string origin;
  std::string base_path;
  if (!SplitCallHomeUrl(url, origin, base_path)) {
    error_out = "Invalid help queue URL (HTTPS or loopback HTTP required)";
    return false;
  }
  httplib::Client cli(origin);
  ConfigureHttpClient(cli, 4);
  const std::string path = base_path + "/api/v1/support/queue";
  auto res = cli.Get(path, BuildHeaders(token, false));
  if (!res) {
    error_out = "Call-Home unreachable: " + httplib::to_string(res.error());
    return false;
  }
  if (res->status < 200 || res->status >= 300) {
    error_out = "Call-Home HTTP " + std::to_string(res->status);
    return false;
  }
  return ParseQueueResponse(res->body, entries_out, error_out);
}

bool SupportCallHomeClient::DeleteRequest(const SupportConfig& config,
                                          const std::string& device_id,
                                          const std::string& request_id) {
  std::string origin;
  std::string base_path;
  if (!SplitCallHomeUrl(config.call_home_url, origin, base_path)) return false;
  httplib::Client cli(origin);
  ConfigureHttpClient(cli, 2);
  const std::string path = base_path + "/api/v1/support/checkin/" + device_id;
  auto headers = BuildHeaders(config.call_home_token, false);
  headers.emplace("X-Support-Request-ID", request_id);
  const auto result = cli.Delete(path, headers);
  return result && ((result->status >= 200 && result->status < 300) || result->status == 404);
}

void SupportCallHomeClient::RunBeaconLoop() {
  for (;;) {
    SupportConfig cfg;
    IdentityProvider provider;
    std::string note, request_id;
    {
      std::unique_lock lock(mutex_);
      if (stop_requested_) break;
      cfg = config_;
      provider = identity_provider_;
      note = note_;
      request_id = request_id_;
      wake_requested_ = false;
    }

    SupportHostIdentity identity = provider ? provider() : SupportHostIdentity{};
    if (!identity.device_id.empty() && identity.signal_online) {
      std::string origin;
      std::string base_path;
      if (!SplitCallHomeUrl(cfg.call_home_url, origin, base_path)) {
        std::lock_guard lock(mutex_);
        status_ = {CallHomeState::Error, "Invalid Call-Home URL",
                   "Help queue URL must use HTTPS or loopback HTTP", 0};
      } else {
        const std::string payload = BuildCheckinPayload(
            identity, note, cfg.require_host_approval);
        httplib::Client cli(origin);
        ConfigureHttpClient(cli, 5);
        const std::string path = base_path + "/api/v1/support/checkin";
        auto headers = BuildHeaders(cfg.call_home_token, true);
        headers.emplace("X-Support-Request-ID", request_id);
        auto res = cli.Post(path, headers, payload, "application/json");
        std::lock_guard lock(mutex_);
        if (res && res->status >= 200 && res->status < 300) {
          last_checked_in_device_id_ = identity.device_id;
          const auto now_epoch = std::chrono::duration_cast<std::chrono::seconds>(
              std::chrono::system_clock::now().time_since_epoch()).count();
          status_ = ParseCheckinResponse(res->body, now_epoch);
        } else {
          const std::string err = res
              ? ("HTTP " + std::to_string(res->status))
              : httplib::to_string(res.error());
          status_ = {CallHomeState::Error, "Call-Home error: " + err, err,
                     status_.last_checkin_epoch};
        }
      }
    } else {
      std::lock_guard lock(mutex_);
      status_ = {CallHomeState::Connecting,
                 identity.device_id.empty() ? "Waiting for Device ID..."
                                            : "Connecting to gateway...",
                 "", status_.last_checkin_epoch};
    }

    std::unique_lock lock(mutex_);
    if (stop_requested_) break;
    const auto interval = std::chrono::seconds(
        identity.device_id.empty() || !identity.signal_online
            ? 2
            : std::clamp(cfg.call_home_interval_sec, 5, 60));
    wake_cv_.wait_for(lock, interval, [&] {
      return stop_requested_ || wake_requested_;
    });
  }
}

}  // namespace crossdesk
