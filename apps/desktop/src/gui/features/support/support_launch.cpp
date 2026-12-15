#include "support_launch.h"

#include <algorithm>
#include <utility>

#include <httplib.h>
#include <nlohmann/json.hpp>

namespace crossdesk {
namespace {

constexpr std::string_view kLinkPrefix = "crossdesk-support://connect/";
constexpr std::string_view kDefaultGateway = "crossdesk.45webs.com";
constexpr int kDefaultGatewayPort = 9099;
constexpr size_t kMaxResponseSize = 16384;

std::mutex launch_mutex;
std::optional<std::string> pending_ticket;

bool ValidTicket(std::string_view ticket) {
  return ticket.size() == 64 &&
      ticket.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

bool ValidGatewayHost(std::string_view host) {
  if (host.empty() || host.size() > 253) return false;
  while (!host.empty()) {
    const auto separator = host.find('.');
    const auto label = host.substr(0, separator);
    if (label.empty() || label.size() > 63 || label.front() == '-' ||
        label.back() == '-' ||
        label.find_first_not_of(
            "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-") !=
            std::string_view::npos) return false;
    if (separator == std::string_view::npos) return true;
    host.remove_prefix(separator + 1);
  }
  return false;
}

SupportLaunchResult ParseRedeemedTarget(const std::string& body, bool default_origin) {
  const auto json = nlohmann::json::parse(body, nullptr, false);
  if (!json.is_object() || !json.contains("requests")) return {};
  const auto& requests = json["requests"];
  if (!requests.is_array() || requests.size() != 1) return {};
  const auto& item = requests.front();
  if (!item.is_object() || item.value("self_hosted", nlohmann::json()) != true ||
      item.value("require_approval", nlohmann::json()) != true ||
      !item.contains("gateway_port") || !item["gateway_port"].is_number_integer()) return {};

  std::string error;
  std::vector<SupportQueueEntry> entries;
  if (!SupportCallHomeClient::ParseQueueResponse(body, entries, error) || entries.size() != 1)
    return {};
  auto& entry = entries.front();
  if (entry.password.size() != 6 ||
      entry.password.find_first_not_of(
          "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos ||
      !ValidGatewayHost(entry.gateway_host)) return {};
  if (default_origin &&
      (entry.gateway_host != kDefaultGateway || entry.gateway_port != kDefaultGatewayPort))
    return {};
  return {SupportLaunchError::None, std::move(entry)};
}

bool SplitSupportLaunchUrl(const std::string& url, bool allow_loopback_http,
                           std::string& origin, std::string& base_path) {
  if (!SplitCallHomeUrl(url, origin, base_path)) return false;
  if (origin.starts_with("http://")) return allow_loopback_http;
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
  return origin.starts_with("https://");
#else
  return false;
#endif
}

bool IsProductionOrigin(std::string_view origin) {
  auto host = origin.substr(8);
  host = host.substr(0, host.find(':'));
  if (host.ends_with('.')) host.remove_suffix(1);
  return std::equal(host.begin(), host.end(), kDefaultGateway.begin(), kDefaultGateway.end(),
      [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a - 'A' + 'a' : a) == b; });
}

void ConfigureClient(httplib::Client& client) {
  client.set_connection_timeout(5);
  client.set_read_timeout(5);
  client.set_write_timeout(5);
  client.set_max_timeout(std::chrono::seconds(12));
  client.set_follow_location(false);
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
  client.enable_server_certificate_verification(true);
  client.enable_server_hostname_verification(true);
#if defined(__linux__)
  std::error_code ec;
  for (const char* path : {"/etc/ssl/certs/ca-certificates.crt",
                           "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem"}) {
    if (std::filesystem::exists(path, ec)) {
      client.set_ca_cert_path(path, "");
      break;
    }
  }
#endif
#endif
}

auto ReadLimitedBody(std::string& body, size_t limit) {
  return [&body, limit](const char* data, size_t size) {
    if (size > limit - body.size()) return false;
    body.append(data, size);
    return true;
  };
}

}  // namespace

bool EnqueueSupportLaunch(std::string_view url) {
  if (url.size() != kLinkPrefix.size() + 64 || !url.starts_with(kLinkPrefix)) return false;
  const auto ticket = url.substr(kLinkPrefix.size());
  if (!ValidTicket(ticket)) return false;

  std::lock_guard lock(launch_mutex);
  if (pending_ticket) return false;
  pending_ticket.emplace(ticket);
  return true;
}

std::optional<std::string> TakeSupportLaunch() {
  std::lock_guard lock(launch_mutex);
  return std::exchange(pending_ticket, std::nullopt);
}

SupportLaunchResult RedeemSupportLaunch(std::string_view ticket,
                                        const std::string& call_home_url,
                                        bool allow_loopback_http) {
  if (!ValidTicket(ticket)) return {};
  std::string origin;
  std::string base_path;
  if (!SplitSupportLaunchUrl(call_home_url.empty() ? "https://crossdesk.45webs.com/support"
                                                  : call_home_url,
                             allow_loopback_http, origin, base_path)) return {};
  httplib::Client client(origin);
  if (!client.is_valid()) return {};
  ConfigureClient(client);
  const auto payload = nlohmann::json{{"ticket", ticket}}.dump();
  std::string body;
  const auto response = client.Post(base_path + "/api/v1/support/redeem", {}, payload,
      "application/json", ReadLimitedBody(body, kMaxResponseSize));
  if (!response) return {};
  if (response->status == 404 || response->status == 410)
    return {SupportLaunchError::Expired, {}};
  if (response->status != 200) return {};
  return ParseRedeemedTarget(body, origin.starts_with("https://") && IsProductionOrigin(origin));
}

bool FetchSupportLaunchPanel(const std::string& url, const std::string& token,
                             std::vector<SupportQueueEntry>& entries, std::string& error,
                             bool allow_loopback_http) {
  entries.clear();
  error.clear();
  std::string origin;
  std::string base_path;
  if (token.empty() || !SplitSupportLaunchUrl(url, allow_loopback_http, origin, base_path)) {
    error = "Configure the support queue URL and technician token in Settings.";
    return false;
  }
  httplib::Client client(origin);
  if (!client.is_valid()) {
    error = "The support queue is unavailable.";
    return false;
  }
  ConfigureClient(client);
  std::string body;
  const auto response = client.Get(base_path + "/api/v1/support/panel",
      {{"Authorization", "Bearer " + token}}, ReadLimitedBody(body, 256 * 1024));
  if (!response || response->status != 200) {
    error = response && response->status == 401
        ? "The technician token cannot access the support queue."
        : "The support queue is unavailable.";
    return false;
  }
  if (!SupportCallHomeClient::ParseQueueResponse(body, entries, error)) return false;
  for (auto& entry : entries) {
    entry.password.clear();
    entry.launch_available = entry.launch_available && entry.require_approval &&
        entry.self_hosted && ValidTicket(entry.request_ref) &&
        ValidGatewayHost(entry.gateway_host) &&
        (!(origin.starts_with("https://") && IsProductionOrigin(origin)) ||
         (entry.gateway_host == kDefaultGateway && entry.gateway_port == kDefaultGatewayPort));
  }
  return true;
}

SupportLaunchResult LaunchSupportQueueEntry(const std::string& url, const std::string& token,
                                            const SupportQueueEntry& entry,
                                            bool allow_loopback_http) {
  std::string origin;
  std::string base_path;
  if (!entry.launch_available || !ValidTicket(entry.request_ref) || token.empty() ||
      !SplitSupportLaunchUrl(url, allow_loopback_http, origin, base_path)) return {};
  httplib::Client client(origin);
  if (!client.is_valid()) return {};
  ConfigureClient(client);
  const auto payload = nlohmann::json{{"device_id", entry.device_id},
                                      {"request_ref", entry.request_ref}}.dump();
  std::string body;
  const auto response = client.Post(base_path + "/api/v1/support/launch",
      {{"Authorization", "Bearer " + token}}, payload, "application/json",
      ReadLimitedBody(body, kMaxResponseSize));
  if (!response) return {};
  if (response->status == 404 || response->status == 410)
    return {SupportLaunchError::Expired, {}};
  if (response->status != 200) return {};
  const auto reply = nlohmann::json::parse(body, nullptr, false);
  if (!reply.is_object()) return {};
  const auto ticket = reply.find("ticket");
  if (ticket == reply.end() || !ticket->is_string()) return {};
  auto result = RedeemSupportLaunch(ticket->get<std::string>(), url, allow_loopback_http);
  if (result.error == SupportLaunchError::None &&
      (result.target.device_id != entry.device_id ||
       result.target.gateway_host != entry.gateway_host ||
       result.target.gateway_port != entry.gateway_port ||
       result.target.queue_type != entry.queue_type)) return {};
  return result;
}

}  // namespace crossdesk
