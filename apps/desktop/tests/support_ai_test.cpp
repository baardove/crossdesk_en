#include "features/support/support_ai.h"

#include <SDL3/SDL.h>
#include <httplib.h>

#include <array>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>

#if defined(__linux__) && !defined(__OHOS__)
#include "platform/linux/speaker_capturer/speaker_capturer_linux.h"
#endif

namespace {
using namespace std::chrono_literals;
using nlohmann::json;
bool capture_started = false;

void Require(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
  }
}

void Wait(crossdesk::SupportAi& ai, const auto& condition) {
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (!condition() && std::chrono::steady_clock::now() < deadline) {
    ai.Tick();
    std::this_thread::sleep_for(5ms);
  }
  Require(condition(), "Timed out waiting for Support AI");
}
}  // namespace

// Replace platform capture with one 10 ms frame per poll.
namespace crossdesk {
MicrophoneCapture::MicrophoneCapture() = default;
MicrophoneCapture::~MicrophoneCapture() = default;
bool MicrophoneCapture::Start() { return capture_started = true; }
bool MicrophoneCapture::Drain(const std::function<void(const char*, size_t)>& send) {
  if (!capture_started) return false;
  std::array<int16_t, 480> frame{};
  send(reinterpret_cast<const char*>(frame.data()), sizeof(frame));
  return true;
}
void MicrophoneCapture::Stop() { capture_started = false; }
}  // namespace crossdesk

int main() {
  Require(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy") && SDL_Init(SDL_INIT_AUDIO),
          "Could not initialize SDL dummy audio");
  httplib::Server server;
  std::atomic<int> status_calls{0}, chats{0}, stop_calls{0};
  std::atomic<bool> wrong_path{false}, invalid_chat{false}, sent_audio{false};
  const std::string base = "/support/api/v1/support/ai/";
  server.Post("/api/v1/support/ai/(.*)", [&](const httplib::Request&, httplib::Response&) {
    wrong_path = true;
  });
  server.Get("/api/v1/support/ai/status", [&](const httplib::Request&, httplib::Response&) {
    wrong_path = true;
  });
  server.Get(base + "status", [&](const httplib::Request& request, httplib::Response& response) {
    const auto auth = request.get_header_value("Authorization");
    if (auth != "Bearer disabled-client-token" && auth != "Bearer test-client-token") {
      response.status = 401;
      return;
    }
    ++status_calls;
    response.set_content(json{{"enabled", auth == "Bearer test-client-token"}}.dump(),
                         "application/json");
  });
  server.Post(base + "chat", [&](const httplib::Request& request, httplib::Response& response) {
    const auto messages = json::parse(request.body).at("messages");
    size_t bytes = 0;
    if (request.get_header_value("Authorization") != "Bearer test-client-token" ||
        messages.size() % 2 == 0 || messages.size() > 15) invalid_chat = true;
    for (size_t i = 0; i < messages.size(); ++i) {
      if (messages[i]["role"] != (i % 2 == 0 ? "user" : "assistant")) invalid_chat = true;
      bytes += messages[i]["text"].get_ref<const std::string&>().size();
    }
    if (bytes > 16000) invalid_chat = true;
    if (++chats == 1) {
      response.status = 503;
      return;
    }
    response.set_content(json{{"reply", std::string(4096, 'a')}}.dump(), "application/json");
  });
  server.Post(base + "live/start", [](const httplib::Request&, httplib::Response& response) {
    response.set_content(R"({"session_id":"test-session"})", "application/json");
  });
  server.Post(base + "live/exchange", [&](const httplib::Request& request, httplib::Response& response) {
    const auto payload = json::parse(request.body);
    if (payload.value("session_id", "") == "test-session" && !payload.value("audio", "").empty())
      sent_audio = true;
    response.set_content(R"({"audio":"","interrupted":false})", "application/json");
  });
  server.Post(base + "live/stop", [&](const httplib::Request& request, httplib::Response& response) {
    if (json::parse(request.body).value("session_id", "") == "test-session") ++stop_calls;
    response.set_content("{}", "application/json");
  });

  const int port = server.bind_to_any_port("127.0.0.1");
  Require(port > 0, "Could not bind the Support AI test server");
  std::thread worker([&] { server.listen_after_bind(); });
  {
    crossdesk::SupportAi ai;
    crossdesk::SupportConfig config;
    config.enabled = true;
    config.call_home_token = "test-client-token";
    config.call_home_url = "http://example.com/support";
    ai.Configure(config);
    Require(!ai.Available(), "Accepted non-loopback HTTP");
    config.call_home_url = "http://127.0.0.1:" + std::to_string(port) + "/support/";
    config.call_home_token = "disabled-client-token";
    ai.Configure(config);
    Require(!ai.Available() && !ai.Send("Premature chat") && !ai.StartLive(),
            "Allowed AI before status was verified");
    Wait(ai, [&] { return status_calls == 1; });
    Require(!ai.Available(), "Enabled AI when the server reported it disabled");

    config.call_home_token = "test-client-token";
    ai.Configure(config);
    Require(!ai.Available(), "Kept stale status after changing credentials");
    Wait(ai, [&] { return ai.Available(); });
    Require(status_calls == 2 && ai.Send("First message"), "Could not send chat");
    Wait(ai, [&] { return !ai.Get().sending; });
    Require(!ai.Get().error.empty() && ai.Get().messages.empty(), "Failed chat kept a dangling user message");
    for (int i = 0; i < 6; ++i) {
      Require(ai.Send(std::string(4096, 'u')), "Could not send follow-up chat");
      Wait(ai, [&] { return !ai.Get().sending; });
    }
    Require(chats == 7 && !invalid_chat && !wrong_path && ai.Get().error.empty(),
            "Chat exceeded the route or conversation constraints");
    Require(ai.StartLive() && !capture_started, "Microphone started before live session was established");
    Wait(ai, [&] { return sent_audio.load(); });
    ai.ToggleMute();
    Require(!capture_started && ai.Get().muted, "Mute did not stop capture");
    ai.StopLive();
    Require(!capture_started && !ai.Live(), "Stop did not release local capture");
    Wait(ai, [&] { return stop_calls == 1; });
  }
  server.stop();
  worker.join();
  SDL_Quit();
}
