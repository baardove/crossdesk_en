#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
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
      "call_home_url": "http://127.0.0.1:8787",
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
  CHECK(cfg.gateway_host == "cli.example.com");
  CHECK(cfg.gateway_port == 9555);
  CHECK(cfg.self_hosted);
  CHECK(cfg.call_home_url == "https://support.cli.example/prefix/");
  CHECK(cfg.call_home_token == "cli-tok");
  CHECK(cfg.default_note == "Printer jammed");
  CHECK(cfg.title == "CLI Helpdesk");

  std::filesystem::remove_all(temp_dir);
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
}

void TestCheckinPayloadAndQueueResponse() {
  crossdesk::SupportHostIdentity id;
  id.device_id = "123456789";
  id.password = "Ab12Cd34";
  id.host_name = "alice-laptop";
  id.user_name = "alice";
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
  CHECK(j.value("user_name", "") == "alice");
  CHECK(j.value("note", "") == "Need Excel help");
  CHECK(j.value("gateway_host", "") == "gw.example.com");
  CHECK(j.value("gateway_port", 0) == 9099);
  CHECK(j.value("self_hosted", false));
  CHECK(j.value("require_approval", false));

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

  CHECK(!crossdesk::SupportCallHomeClient::ParseQueueResponse("{bad", entries,
                                                             error));
  CHECK(!error.empty());
}

}  // namespace

int main() {
  TestGatewayParsing();
  TestJsonParsing();
  TestLoadSupportConfigSidecarAndCli();
  TestSplitCallHomeUrl();
  TestCheckinPayloadAndQueueResponse();
  std::cout << "support_mode_test: ALL PASSED\n";
  return 0;
}
