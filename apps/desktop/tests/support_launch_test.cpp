#include "support_launch.h"

#include <atomic>
#include <iostream>
#include <stdexcept>
#include <thread>

#include <httplib.h>
#include <nlohmann/json.hpp>

namespace {

const std::string kPrefix = "crossdesk-support://connect/";
const std::string kTicket(64, 'a');

void Require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void TestQueue() {
  using namespace crossdesk;

  Require(!EnqueueSupportLaunch("https://connect/" + kTicket), "wrong scheme accepted");
  Require(!EnqueueSupportLaunch(kPrefix + kTicket + "?url=https://invalid.test"),
          "query accepted");
  Require(!EnqueueSupportLaunch(kPrefix + kTicket + "/"), "trailing slash accepted");
  Require(!EnqueueSupportLaunch(kPrefix + kTicket + "#fragment"), "fragment accepted");
  Require(!EnqueueSupportLaunch(kPrefix + kTicket.substr(1)), "short ticket accepted");
  Require(!EnqueueSupportLaunch(kPrefix + std::string(64, 'A')), "uppercase ticket accepted");
  Require(EnqueueSupportLaunch(kPrefix + kTicket), "valid ticket rejected");
  Require(!EnqueueSupportLaunch(kPrefix + std::string(64, 'b')), "full queue overwritten");
  Require(TakeSupportLaunch() == kTicket && !TakeSupportLaunch(), "ticket consumed incorrectly");
}

void TestRedemption() {
  using namespace crossdesk;
  using nlohmann::json;

  const json entry = {
      {"device_id", "123456789"}, {"password", "aB12z9"},
      {"self_hosted", true}, {"require_approval", true},
      {"gateway_host", "gateway.example.test"}, {"gateway_port", 9099},
  };

  struct TestServer {
    httplib::Server server;
    std::thread worker;
    ~TestServer() {
      server.stop();
      if (worker.joinable()) worker.join();
    }
  } fixture;
  std::atomic<unsigned> requests = 0;
  std::atomic<unsigned> redirects = 0;
  std::atomic<bool> moved_queue = false;
  const std::string request_ref(64, 'd');
  fixture.server.Get("/support/api/v1/support/panel", [&](const auto& req, auto& res) {
    if (req.get_header_value("Authorization") != "Bearer technician-test") {
      res.status = 401;
      return;
    }
    auto panel_entry = entry;
    panel_entry.erase("password");
    panel_entry["request_ref"] = request_ref;
    panel_entry["launch_available"] = true;
    res.set_content(json{{"requests", {panel_entry}}}.dump(), "application/json");
  });
  fixture.server.Post("/support/api/v1/support/launch", [&](const auto& req, auto& res) {
    if (req.get_header_value("Authorization") != "Bearer technician-test") {
      res.status = 401;
      return;
    }
    const auto payload = json::parse(req.body, nullptr, false);
    if (payload != json{{"device_id", "123456789"}, {"request_ref", request_ref}} ||
        moved_queue) {
      res.status = 404;
      return;
    }
    res.set_content(json{{"ticket", kTicket}}.dump(), "application/json");
  });
  fixture.server.Get("/redirect", [&](const auto&, auto& res) {
    ++redirects;
    res.set_content("unexpected redirect", "text/plain");
  });
  fixture.server.Post("/support/api/v1/support/redeem", [&](const auto& req, auto& res) {
    ++requests;
    const auto payload = json::parse(req.body, nullptr, false);
    if (req.has_header("Authorization") || !req.get_header_value("Content-Type").starts_with("application/json")
        || !payload.is_object() || payload.size() != 1 || !payload.contains("ticket") ||
        !payload["ticket"].is_string()) {
      res.status = 400;
      return;
    }

    const auto ticket = payload["ticket"].template get<std::string>();
    if (ticket.size() != 64 || ticket != std::string(64, ticket.front())) {
      res.status = 400;
      return;
    }
    auto response_entry = entry;
    switch (ticket.front()) {
      case 'a': break;
      case 'b':
        res.status = 410;
        return;
      case 'c':
        res.set_redirect("/redirect");
        return;
      case 'd':
        res.set_content(json{{"requests", {entry, nullptr}}}.dump(), "application/json");
        return;
      case 'e':
        response_entry.erase("require_approval");
        break;
      case 'f':
        response_entry["gateway_host"] = "https://gateway.example.test/path";
        break;
      case '0':
        response_entry["password"] = "bad!!!";
        break;
      case '1':
        response_entry["gateway_port"] = 65536;
        break;
      case '2':
        response_entry["self_hosted"] = false;
        break;
      case '3':
        res.set_content(std::string(20000, ' '), "application/json");
        return;
      default:
        res.status = 500;
        return;
    }
    res.set_content(json{{"requests", {response_entry}}}.dump(), "application/json");
  });
  const int port = fixture.server.bind_to_any_port("127.0.0.1");
  Require(port > 0, "could not bind HTTP test stub");
  fixture.worker = std::thread([&] { fixture.server.listen_after_bind(); });
  fixture.server.wait_until_ready();
  const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/support/";

  Require(RedeemSupportLaunch(kTicket, url).error == SupportLaunchError::Unavailable,
          "production permitted HTTP");
  Require(RedeemSupportLaunch("bad-ticket", url, true).error == SupportLaunchError::Unavailable,
          "redeemed an invalid ticket");
  Require(requests == 0, "invalid requests reached the stub");
  const auto result = RedeemSupportLaunch(kTicket, url, true);
  Require(result.error == SupportLaunchError::None && result.target.device_id == "123456789" &&
          result.target.password == "aB12z9" && result.target.gateway_host == "gateway.example.test" &&
          result.target.gateway_port == 9099, "valid redemption failed");
  Require(RedeemSupportLaunch(std::string(64, 'b'), url, true).error == SupportLaunchError::Expired,
          "expired ticket was not recognized");
  for (const char scenario : std::string("cdef0123")) {
    Require(RedeemSupportLaunch(std::string(64, scenario), url, true).error ==
                SupportLaunchError::Unavailable,
            "invalid redemption was accepted");
  }
  Require(requests == 10 && redirects == 0, "request count or redirect handling was incorrect");

  std::vector<SupportQueueEntry> entries;
  std::string error;
  Require(FetchSupportLaunchPanel(url, "technician-test", entries, error, true) &&
          error.empty() && entries.size() == 1 && entries[0].password.empty() &&
          entries[0].launch_available, "native queue did not load a redacted entry");
  Require(LaunchSupportQueueEntry(url, "technician-test", entries[0], true).error ==
              SupportLaunchError::None,
          "native queue failed to authorize and redeem a request");
  moved_queue = true;
  Require(LaunchSupportQueueEntry(url, "technician-test", entries[0], true).error ==
              SupportLaunchError::Expired && requests == 11,
          "a stale request proceeded to redemption");
  Require(!FetchSupportLaunchPanel(url, "incorrect-test-token", entries, error, true) &&
          entries.empty() && !error.empty(), "unauthorized native queue kept stale results");
}

}  // namespace

int main() {
  try {
    TestQueue();
    TestRedemption();
    std::cout << "support_launch_test: ALL PASSED\n";
  } catch (const std::exception& error) {
    std::cerr << "support_launch_test: " << error.what() << '\n';
    return 1;
  }
}
