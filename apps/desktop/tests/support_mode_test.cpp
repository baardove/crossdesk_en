#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>

#include "nlohmann/json.hpp"
#include "gui/features/settings/display_name.h"
#include "gui/runtime/peer_display_name.h"
#include "support_mode.h"

#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "CHECK FAILED (" << __FILE__ << ":" << __LINE__ << "): "    \
                << #cond << "\n";                                              \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

namespace {

void TestPeerDisplayName() {
  using crossdesk::ReadPeerDisplayName;
  const auto legacy = nlohmann::json::parse(R"({"host_info":{"host_name":"old-machine"}})");
  CHECK(ReadPeerDisplayName(legacy).empty());
  for (const auto* invalid : {"null", "17", "true", "[]", "{}"}) {
    auto malformed = legacy;
    malformed["host_info"]["display_name"] = nlohmann::json::parse(invalid);
    CHECK(ReadPeerDisplayName(malformed).empty());
  }
  auto named = legacy;
  named["host_info"]["display_name"] = "  Ada\nLovelace ";
  CHECK(ReadPeerDisplayName(named) == "Ada Lovelace");
  CHECK(named["host_info"]["host_name"] == "old-machine");
}

void TestDisplayName() {
  using crossdesk::SanitizeDisplayName;
  CHECK(SanitizeDisplayName("").empty());
  CHECK(SanitizeDisplayName(" \t\n\u200b\u202e").empty());
  CHECK(SanitizeDisplayName("  Bård\t Ove\n  李  ") == "Bård Ove 李");
  CHECK(SanitizeDisplayName("\u2067Ana\u2069\u202e\u200f") == "Ana");
  CHECK(SanitizeDisplayName("Ana\u2028María") == "Ana María");
  CHECK(SanitizeDisplayName("A\xed\xa0\x80").empty());
  CHECK(SanitizeDisplayName("A\xf0\x9f").empty());
  CHECK(SanitizeDisplayName(std::string(39, 'a') + "🦋b") == std::string(39, 'a') + "🦋");
  CHECK(SanitizeDisplayName(std::string(39, 'a') + " b") == std::string(39, 'a'));
}

void TestGatewayParsing() {
  std::string host;
  int port = 9099;

  CHECK(crossdesk::ParseSupportGatewayEndpoint("relay.example.com:9443", host,
                                               port));
  CHECK(host == "relay.example.com");
  CHECK(port == 9443);

  port = 9099;
  CHECK(crossdesk::ParseSupportGatewayEndpoint("10.10.0.5", host, port));
  CHECK(host == "10.10.0.5");
  CHECK(port == 9099);

  CHECK(crossdesk::ParseSupportGatewayEndpoint("[::1]:9443", host, port));
  CHECK(host == "::1");
  CHECK(port == 9443);

  CHECK(!crossdesk::ParseSupportGatewayEndpoint("", host, port));
  CHECK(!crossdesk::ParseSupportGatewayEndpoint("host:70000", host, port));
  CHECK(!crossdesk::ParseSupportGatewayEndpoint("host:abc", host, port));
}

void TestJsonParsing() {
  const std::string valid_json = R"({
    "enabled": true,
    "lock_gateway": false,
    "require_host_approval": true,
    "title": "Acme Support",
    "subtitle": "Waiting for IT",
    "gateway_host": "gw.acme.test",
    "gateway_port": 9443,
    "self_hosted": true,
    "call_home_url": "https://support.acme.test/queue/",
    "call_home_token": "tok-abc",
    "default_note": "VPN issue",
    "call_home_interval_sec": 15
  })";

  crossdesk::SupportConfig cfg;
  CHECK(crossdesk::ParseSupportConfigJson(valid_json, cfg));
  CHECK(cfg.enabled);
  CHECK(!cfg.lock_gateway);
  CHECK(cfg.require_host_approval);
  CHECK(cfg.title == "Acme Support");
  CHECK(cfg.subtitle == "Waiting for IT");
  CHECK(cfg.gateway_host == "gw.acme.test");
  CHECK(cfg.gateway_port == 9443);
  CHECK(cfg.self_hosted);
  CHECK(cfg.call_home_url == "https://support.acme.test/queue/");
  CHECK(cfg.call_home_token == "tok-abc");
  CHECK(cfg.default_note == "VPN issue");
  CHECK(cfg.call_home_interval_sec == 15);

  crossdesk::SupportConfig bad_cfg;
  CHECK(!crossdesk::ParseSupportConfigJson("{invalid json", bad_cfg));
}

void TestLoadSupportConfigSidecarAndCli() {
  const auto unique_suffix = std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count());
  const std::filesystem::path temp_dir =
      std::filesystem::temp_directory_path() /
      ("crossdesk_support_test_" + unique_suffix);
  std::filesystem::create_directories(temp_dir);

  {
    std::ofstream out(temp_dir / "support.json");
    out << R"({
      "enabled": true,
      "gateway_host": "sidecar.example.com",
      "gateway_port": 9099,
      "self_hosted": true,
      "call_home_url": "https://queue.example.com",
      "call_home_token": "sidecar-tok",
      "default_note": "Initial note"
    })";
  }

  std::string arg0 = "crossdesk";
  std::string arg1 = "--support";
  std::string arg2 = "--support-gateway=cli.example.com:9555";
  std::string arg3 = "--support-call-home=https://support.cli.example/prefix/";
  std::string arg4 = "--support-token=cli-tok";
  std::string arg5 = "--support-note=Printer jammed";
  std::string arg6 = "--support-title=CLI Helpdesk";
  std::vector<char*> argv = {arg0.data(), arg1.data(), arg2.data(), arg3.data(),
                             arg4.data(), arg5.data(), arg6.data()};

  CHECK(crossdesk::HasSupportCliFlag(static_cast<int>(argv.size()),
                                     argv.data()));
  const auto cfg = crossdesk::LoadSupportConfig(
      static_cast<int>(argv.size()), argv.data(), temp_dir);
  CHECK(cfg.enabled);
  CHECK(cfg.configuration_error.empty());
#if defined(CROSSDESK_SUPPORT_ONLY) && CROSSDESK_SUPPORT_ONLY
  CHECK(cfg.dedicated);
  CHECK(cfg.lock_gateway);
  CHECK(cfg.require_host_approval);
  CHECK(cfg.gateway_host == "sidecar.example.com");
  CHECK(cfg.gateway_port == 9099);
  CHECK(cfg.self_hosted);
  CHECK(cfg.call_home_url == "https://queue.example.com");
  CHECK(cfg.call_home_token == "sidecar-tok");

  // CLI overrides cannot rescue an incomplete or non-private profile.
  auto sidecar = nlohmann::json::parse(std::ifstream(temp_dir / "support.json"));
  sidecar["self_hosted"] = false;
  std::ofstream(temp_dir / "support.json") << sidecar;
  const auto public_gateway = crossdesk::LoadSupportConfig(
      static_cast<int>(argv.size()), argv.data(), temp_dir);
  CHECK(!public_gateway.configuration_error.empty());

  sidecar["self_hosted"] = true;
  sidecar.erase("call_home_token");
  std::ofstream(temp_dir / "support.json") << sidecar;
  const auto missing_token = crossdesk::LoadSupportConfig(
      static_cast<int>(argv.size()), argv.data(), temp_dir);
  CHECK(!missing_token.configuration_error.empty());
  CHECK(missing_token.call_home_token.empty());

  sidecar["call_home_token"] = "sidecar-tok";
  sidecar["call_home_url"] = "http://127.0.0.1:8787";
  std::ofstream(temp_dir / "support.json") << sidecar;
  const auto insecure_queue = crossdesk::LoadSupportConfig(
      static_cast<int>(argv.size()), argv.data(), temp_dir);
  CHECK(!insecure_queue.configuration_error.empty());
#else
  CHECK(cfg.gateway_host == "cli.example.com");
  CHECK(cfg.gateway_port == 9555);
  CHECK(cfg.self_hosted);
  CHECK(cfg.call_home_url == "https://support.cli.example/prefix/");
  CHECK(cfg.call_home_token == "cli-tok");
  CHECK(cfg.default_note == "Printer jammed");
  CHECK(cfg.title == "CLI Helpdesk");
#endif

  std::filesystem::remove_all(temp_dir);
}

void TestCheckinQueuePosition() {
  using crossdesk::SupportCallHomeClient;
  const auto modern = SupportCallHomeClient::ParseCheckinResponse(
      R"({"queue_type":"software","queue_position":2})", 123);
  CHECK(modern.state == crossdesk::CallHomeState::Online);
  CHECK(modern.last_checkin_epoch == 123);
  CHECK(modern.queue_type == "software");
  CHECK(modern.queue_position == 2);
  CHECK(modern.status_text ==
        "You are in the queue: Software - you are number 2 in the line.");

  for (const std::string payload : {
           R"({"queue_type":"hardware"})",
           R"({"queue_type":"hardware","queue_position":0})",
           R"({"queue_type":"hardware","queue_position":-1})",
           R"({"queue_type":"hardware","queue_position":1.5})",
           R"({"queue_type":"hardware","queue_position":"2"})",
           R"({"queue_type":"hardware","queue_position":18446744073709551615})"}) {
    const auto result = SupportCallHomeClient::ParseCheckinResponse(payload, 0);
    CHECK(result.queue_position == 0);
    CHECK(result.status_text == "You are in the queue: Hardware.");
  }

  const auto unknown_queue = SupportCallHomeClient::ParseCheckinResponse("", 0);
  CHECK(unknown_queue.status_text == "You are in the queue.");
}

void TestSplitCallHomeUrl() {
  std::string origin;
  std::string base_path;

  CHECK(crossdesk::SplitCallHomeUrl("https://gw.example.com:9100/support/",
                                    origin, base_path));
  CHECK(origin == "https://gw.example.com:9100");
  CHECK(base_path == "/support");

  CHECK(crossdesk::SplitCallHomeUrl("http://127.0.0.1:8787", origin,
                                    base_path));
  CHECK(origin == "http://127.0.0.1:8787");
  CHECK(base_path.empty());

  CHECK(!crossdesk::SplitCallHomeUrl("ftp://invalid.example.com", origin,
                                     base_path));
  CHECK(!crossdesk::SplitCallHomeUrl("not-a-url", origin, base_path));
  CHECK(!crossdesk::SplitCallHomeUrl("http://gw.example.com:8787", origin, base_path));
  CHECK(!crossdesk::SplitCallHomeUrl("https://token@gw.example.com", origin, base_path));
  CHECK(crossdesk::SplitCallHomeUrl("http://[::1]:8787", origin, base_path));
}

void TestCheckinPayloadAndQueueResponse() {
  crossdesk::SupportHostIdentity id;
  id.device_id = "123456789";
  id.password = "Ab12Cd34";
  id.host_name = "alice-laptop";
  id.user_name = "  Alice   Ødegård  ";
  id.gateway_host = "gw.example.com";
  id.gateway_port = 9099;
  id.self_hosted = true;
  id.platform = "windows";
  id.version = "1.7.8-BOM-branch-0.7";
  id.signal_online = true;

  const std::string payload = crossdesk::SupportCallHomeClient::BuildCheckinPayload(
      id, "Need Excel help", true);
  const auto j = nlohmann::json::parse(payload);
  CHECK(j.value("device_id", "") == "123456789");
  CHECK(j.value("password", "") == "Ab12Cd34");
  CHECK(j.value("host_name", "") == "alice-laptop");
  CHECK(j.value("user_name", "") == "Alice Ødegård");
  id.user_name.clear();
  CHECK(nlohmann::json::parse(crossdesk::SupportCallHomeClient::BuildCheckinPayload(
      id, "", true)).at("user_name") == "");
  CHECK(j.value("note", "") == "Need Excel help");
  CHECK(j.value("gateway_host", "") == "gw.example.com");
  CHECK(j.value("gateway_port", 0) == 9099);
  CHECK(j.value("self_hosted", false));
  CHECK(j.value("require_approval", false));
  CHECK(!j.contains("queue_type"));
  id.queue_type = "auto";
  CHECK(nlohmann::json::parse(crossdesk::SupportCallHomeClient::BuildCheckinPayload(
      id, "VPN not connecting", true)).value("queue_type", "") == "auto");
  id.queue_type = "software";
  CHECK(nlohmann::json::parse(crossdesk::SupportCallHomeClient::BuildCheckinPayload(
      id, "", true)).value("queue_type", "") == "software");

  const std::string queue_body = R"({
    "requests": [
      {
        "device_id": "123456789",
        "password": "Ab12Cd34",
        "host_name": "alice-laptop",
        "user_name": "alice",
        "note": "Need Excel help",
        "gateway_host": "gw.example.com",
        "gateway_port": 9099,
        "self_hosted": true,
        "platform": "windows",
        "version": "1.7.8-BOM-branch-0.7",
        "waiting_seconds": 12,
        "require_approval": true
      }
    ]
  })";

  std::vector<crossdesk::SupportQueueEntry> entries;
  std::string error;
  CHECK(crossdesk::SupportCallHomeClient::ParseQueueResponse(queue_body,
                                                            entries, error));
  CHECK(entries.size() == 1);
  CHECK(entries[0].device_id == "123456789");
  CHECK(entries[0].password == "Ab12Cd34");
  CHECK(entries[0].host_name == "alice-laptop");
  CHECK(entries[0].note == "Need Excel help");
  CHECK(entries[0].waiting_seconds == 12);
  CHECK(entries[0].require_approval);
  CHECK(entries[0].queue_type == "general");

  CHECK(crossdesk::SupportCallHomeClient::ParseQueueResponse(
      R"({"requests":[{"device_id":"123456789","queue_type":"hardware"}]})",
      entries, error));
  CHECK(entries.size() == 1);
  CHECK(entries[0].queue_type == "hardware");
  CHECK(!entries[0].require_approval);

  CHECK(!crossdesk::SupportCallHomeClient::ParseQueueResponse(
      R"({"requests":[{"device_id":"123456789","gateway_port":4294967297},{"device_id":7}]})",
      entries, error));
  CHECK(entries.empty());
  CHECK(!crossdesk::SupportCallHomeClient::ParseQueueResponse("{bad", entries,
                                                             error));
  CHECK(!error.empty());
}

void TestCancellationOfInFlightCheckin() {
  using namespace std::chrono_literals;
  httplib::Server server;
  std::promise<std::string> checked_in, deleted;
  auto checkin = checked_in.get_future();
  auto deletion = deleted.get_future();
  std::promise<void> finish_checkin;
  auto finish = finish_checkin.get_future();
  server.Post("/api/v1/support/checkin", [&](const auto& request, auto& response) {
    checked_in.set_value(request.get_header_value("X-Support-Request-ID"));
    CHECK(finish.wait_for(3s) == std::future_status::ready);
    response.status = 204;
  });
  server.Delete("/api/v1/support/checkin/123456789", [&](const auto& request, auto& response) {
    deleted.set_value(request.get_header_value("X-Support-Request-ID"));
    response.status = 204;
  });
  const int port = server.bind_to_any_port("127.0.0.1");
  CHECK(port > 0);
  std::thread listening([&] { server.listen_after_bind(); });

  crossdesk::SupportConfig config;
  config.call_home_url = "http://127.0.0.1:" + std::to_string(port);
  crossdesk::SupportCallHomeClient client;
  client.StartHostBeacon(config, [] {
    crossdesk::SupportHostIdentity identity;
    identity.device_id = "123456789";
    identity.signal_online = true;
    return identity;
  });

  CHECK(checkin.wait_for(3s) == std::future_status::ready);
  const auto request_id = checkin.get();
  CHECK(request_id.size() == 64);
  auto cancelling = std::async(std::launch::async, [&] { client.Stop(); });
  CHECK(cancelling.wait_for(100ms) == std::future_status::timeout);
  finish_checkin.set_value();
  CHECK(cancelling.wait_for(3s) == std::future_status::ready);
  CHECK(deletion.wait_for(3s) == std::future_status::ready);
  CHECK(deletion.get() == request_id);
  server.stop();
  listening.join();
}

}  // namespace

int main() {
  TestDisplayName();
  TestPeerDisplayName();
  TestGatewayParsing();
  TestJsonParsing();
  TestLoadSupportConfigSidecarAndCli();
  TestCheckinQueuePosition();
  TestSplitCallHomeUrl();
  TestCheckinPayloadAndQueueResponse();
  TestCancellationOfInFlightCheckin();
  std::cout << "support_mode_test: ALL PASSED\n";
  return 0;
}
