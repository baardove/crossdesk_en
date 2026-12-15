#include "features/support/support_ai.h"
#include "features/support/gemini_live_protocol.h"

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
  namespace live = crossdesk::gemini_live;
  const auto setup = live::Setup();
  Require(setup["setup"]["model"] == "models/gemini-4-live" &&
              setup["setup"]["generationConfig"]["responseModalities"] == json::array({"AUDIO"}),
          "Gemini Live defaults to the voice model and audio response mode");
  Require(!setup["setup"]["generationConfig"].contains("speechConfig"),
          "The default Gemini Live voice omits speech configuration");
  const auto kore_setup = live::Setup("models/gemini-4-live", "Kore");
  Require(kore_setup["setup"]["generationConfig"]["speechConfig"]["voiceConfig"]
                    ["prebuiltVoiceConfig"]["voiceName"] == "Kore",
          "Gemini Live sends the selected prebuilt voice in speech configuration");
  for (const auto voice : live::kVoices) {
    Require(!voice.empty() && live::ValidVoice(voice),
            "Every Gemini Live preset is a valid nonempty voice name");
  }
  Require(live::ValidVoice("Live_voice-2.1") && !live::ValidVoice(std::string(129, 'x')),
          "Gemini Live accepts bounded bare voice names");
  for (std::string_view invalid : {"https://example.test/Kore", "voices/Kore", "Kore live",
                                   "Kore\n", "voice?name=Kore", ".."}) {
    Require(!live::ValidVoice(invalid) && live::Setup(live::kDefaultModel, invalid).is_null(),
            "Gemini Live refuses invalid voice names before setup");
  }
  Require(live::NormalizeModel(" \t\r\n") == "gemini-4-live" &&
              live::NormalizeModel(" Gemini_live-2.1 ") == "Gemini_live-2.1" &&
              live::Setup(" models/Gemini_live-2.1\n")["setup"]["model"] == "models/Gemini_live-2.1",
          "Gemini Live normalizes default and custom model IDs");
  for (std::string_view invalid : {"https://example.test/models/live", "models/models/live",
                                   "models/", "../live", "model?alt=live", "model name", "."}) {
    Require(live::NormalizeModel(invalid).empty() && live::Setup(invalid).is_null(),
            "Gemini Live rejects invalid model IDs before setup");
  }
  Require(live::NormalizeModel(std::string(128, 'x')).size() == 128 &&
              live::NormalizeModel(std::string(129, 'x')).empty(),
          "Gemini Live bounds the model ID length");
  const auto audio = live::Audio("AQI=");
  Require(audio["realtimeInput"]["audio"]["mimeType"] == "audio/pcm;rate=16000" &&
              audio["realtimeInput"]["audio"]["data"] == "AQI=" &&
              live::EndAudio()["realtimeInput"]["audioStreamEnd"] == true,
          "Gemini Live sends PCM frames and stops its audio input stream on mute");
  const auto content = json::parse(R"({"serverContent":{"interrupted":true,"modelTurn":{"parts":[
      {"inlineData":{"mimeType":"audio/pcm;rate=24000","data":"AQI="}},
      {"inlineData":{"mimeType":"audio/pcm;rate=16000","data":"invalid"}},
      {"text":"Not an audio frame"}
  ]}}})");
  const auto frame = live::Read(content);
  Require(frame.interrupted && frame.audio.size() == 1 && frame.audio.front() == "AQI=",
          "Gemini Live plays only 24 kHz audio and observes interruption");
  Require(live::Read(json::parse(R"({"setupComplete":{}})")).ready &&
              live::Read(json::parse(R"({"goAway":{}})")).closed &&
              !live::Read(json::parse(R"({"setupComplete":null})")).ready,
          "Gemini Live handles readiness and server shutdown");
  {
    crossdesk::SupportAi local;
    local.ConfigureGeminiLive("invalid&key");
    Require(!local.LiveAvailable(), "Invalid Gemini credential must not be used");
    local.ConfigureGeminiLive("synthetic.key-for-test");
    Require(local.LiveAvailable() && !local.Live(),
            "A dotted Gemini key enables direct Live without starting it");
    local.ConfigureGeminiLive("fake-test-key");
    Require(local.LiveAvailable() && !local.Available() && !local.Live() &&
                !local.Send("No request should be sent"),
            "The Gemini Live key enables voice only after explicit start");
    local.ConfigureGeminiLive("fake-test-key", "models/invalid/model");
    Require(!local.LiveAvailable() && !local.StartLive(),
            "An invalid configured model disables direct Gemini Live");
    local.ConfigureGeminiLive("fake-test-key", " models/custom-live-2.1 ");
    Require(local.LiveAvailable() && !local.Live(),
            "A custom model keeps Gemini Live available without starting it");
    local.ConfigureGeminiLive("fake-test-key", "gemini-4-live", "voices/Kore");
    Require(!local.LiveAvailable() && !local.StartLive(),
            "An invalid configured voice disables direct Gemini Live");
    local.ConfigureGeminiLive("fake-test-key", "gemini-4-live", "Kore");
    Require(local.LiveAvailable() && !local.Live(),
            "A selected voice keeps Gemini Live available without starting it");
    local.ConfigureGeminiLive("");
    Require(!local.LiveAvailable(), "Removing the key disables Gemini Live");
  }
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
