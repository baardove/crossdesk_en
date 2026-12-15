#ifndef CROSSDESK_SUPPORT_AI_H
#define CROSSDESK_SUPPORT_AI_H

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "features/devices/microphone_capture.h"
#include "features/support/support_mode.h"

namespace crossdesk {

class SupportAi {
 public:
  struct Message {
    std::string role, text;
  };
  struct Snapshot {
    std::vector<Message> messages;
    bool sending = false, live = false, muted = false;
    std::string error;
  };

  SupportAi();
  ~SupportAi();

  void Configure(const SupportConfig& config);
  bool Available() const { return available_; }
  void ConfigureGeminiLive(std::string key, std::string model = "gemini-4-live",
                           std::string voice = {});
  bool LiveAvailable() const;
  bool Send(std::string text);
  bool StartLive();
  void StopLive();
  void ToggleMute();
  void Tick();
  Snapshot Get() const { return state_; }
  bool Live() const { return state_.live; }

 private:
  struct Endpoint {
    std::string origin, base_path, token;
    bool operator==(const Endpoint&) const = default;
  };
  static Endpoint ParseEndpoint(const SupportConfig& config);
  static std::future<nlohmann::json> Request(
      Endpoint endpoint, const char* operation, std::optional<nlohmann::json> body);
  void TickStatus();
  bool StartDevices();
  void PlayAudio(std::string_view pcm, bool interrupted);
  void StopDevices();
  void TickLiveResponse();
  void TickGeminiLive();
  class GeminiSocket;
  std::unique_ptr<GeminiSocket> gemini_socket_;
  std::string gemini_key_;
  std::string gemini_model_;
  std::string gemini_voice_;

  Endpoint endpoint_, live_endpoint_, chat_endpoint_;
  std::future<nlohmann::json> status_request_, chat_, live_request_;
  enum class Operation { start, exchange, stop };
  Operation operation_ = Operation::stop;
  std::string session_id_, pending_pcm_;
  std::chrono::steady_clock::time_point check_status_at_{}, exchange_at_;
  Snapshot state_;
  bool available_ = false;
  bool discard_status_reply_ = false;
  bool discard_chat_reply_ = false;
  MicrophoneCapture capture_;
  SDL_AudioStream* playback_ = nullptr;
};

}  // namespace crossdesk

#endif
