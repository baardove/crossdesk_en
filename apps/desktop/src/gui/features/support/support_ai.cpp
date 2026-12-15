#include "features/support/support_ai.h"

#include <SDL3/SDL_audio.h>
#include <httplib.h>
#include <openssl/evp.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string_view>

namespace crossdesk {
namespace {
using nlohmann::json;
using namespace std::chrono_literals;
constexpr auto kStatusInterval = 1min;
constexpr size_t kMaxText = 4096;
constexpr size_t kMaxRequestMessages = 15;
constexpr size_t kMaxRequestText = 16000;
constexpr size_t kMaxCaptureBytes = 16000 * 2 / 4;
constexpr size_t kMaxPlaybackBytes = 24000 * 2 / 2;
constexpr size_t kMaxResponse = 128 * 1024;

std::string Encode(std::string_view pcm) {
  if (pcm.empty()) return {};
  const auto buffer = reinterpret_cast<const unsigned char*>(pcm.data());
  std::string encoded((pcm.size() + 2) / 3 * 4 + 1, '\0');
  encoded.resize(EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()), buffer, pcm.size()));
  return encoded;
}

std::string Decode(std::string_view encoded) {
  if (encoded.empty() || encoded.size() % 4 || encoded.size() > (kMaxPlaybackBytes + 2) / 3 * 4) return {};
  const size_t padding = encoded.ends_with("==") ? 2 : encoded.ends_with('=') ? 1 : 0;
  std::string decoded(encoded.size() / 4 * 3, '\0');
  const int length = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(decoded.data()),
      reinterpret_cast<const unsigned char*>(encoded.data()), encoded.size());
  if (length < static_cast<int>(padding) || (length - padding) % 2 != 0) return {};
  decoded.resize(length - padding);
  return decoded;
}

bool Ready(const std::future<json>& request) {
  return request.valid() && request.wait_for(0ms) == std::future_status::ready;
}

json Result(std::future<json>& future) {
  try { return future.get(); }
  catch (...) { return {}; }
}
}  // namespace

SupportAi::Endpoint SupportAi::ParseEndpoint(const SupportConfig& config) {
  if (!config.enabled || config.call_home_token.empty() || config.call_home_token.size() > 4096 ||
      config.call_home_token.find_first_of("\r\n") != std::string::npos) return {};
  std::string origin, path;
  if (!SplitCallHomeUrl(config.call_home_url, origin, path)) return {};
  return {std::move(origin), std::move(path), config.call_home_token};
}

std::future<json> SupportAi::Request(
    Endpoint endpoint, const char* operation, std::optional<json> body) {
  return std::async(std::launch::async, [endpoint = std::move(endpoint), operation, body = std::move(body)] {
    httplib::Client client(endpoint.origin);
    client.set_connection_timeout(3);
    const std::string_view route = operation;
    client.set_read_timeout(route == "live/start" ? 20 : route == "chat" ? 15 : 4);
    client.set_write_timeout(4);
    client.set_follow_location(false);
#if defined(CPPHTTPLIB_OPENSSL_SUPPORT)
    client.enable_server_certificate_verification(true);
#if defined(__linux__)
    for (const char* ca : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem"}) {
      std::error_code ec;
      if (std::filesystem::exists(ca, ec)) {
        client.set_ca_cert_path(ca, "");
        break;
      }
    }
#endif
#endif
    const auto target = endpoint.base_path + "/api/v1/support/ai/" + operation;
    const httplib::Headers headers{{"Authorization", "Bearer " + endpoint.token}};
    const auto result = body ? client.Post(target, headers, body->dump(), "application/json")
                             : client.Get(target, headers);
    if (!result || result->status != 200 || result->body.size() > kMaxResponse) return json{};
    return json::parse(result->body, nullptr, false);
  });
}

SupportAi::~SupportAi() {
  StopLive();
  while (live_request_.valid()) {
    live_request_.wait();
    TickLiveResponse();
  }
}

void SupportAi::Configure(const SupportConfig& config) {
  auto endpoint = ParseEndpoint(config);
  if (endpoint == endpoint_) return;
  StopLive();
  discard_chat_reply_ = chat_.valid();
  state_.messages.clear();
  state_.error.clear();
  endpoint_ = std::move(endpoint);
  available_ = false;
  discard_status_reply_ = status_request_.valid();
  check_status_at_ = {};
  TickStatus();
}

void SupportAi::TickStatus() {
  if (Ready(status_request_)) {
    const auto result = Result(status_request_);
    if (!discard_status_reply_) {
      const auto enabled = result.find("enabled");
      const bool available = enabled != result.end() && enabled->is_boolean() && enabled->get<bool>();
      if (!available && available_) StopLive();
      available_ = available;
    }
    discard_status_reply_ = false;
  }

  const auto now = std::chrono::steady_clock::now();
  if (endpoint_.origin.empty() || status_request_.valid() || now < check_status_at_) return;
  check_status_at_ = now + kStatusInterval;
  status_request_ = Request(endpoint_, "status", std::nullopt);
}

bool SupportAi::Send(std::string text) {
  if (!Available() || chat_.valid() || text.size() > kMaxText ||
      text.find_first_not_of(" \t\r\n") == std::string::npos) return false;
  state_.error.clear();
  size_t total = text.size();
  size_t first = state_.messages.size();
  while (first >= 2 && state_.messages.size() - first + 3 <= kMaxRequestMessages) {
    const size_t pair_size = state_.messages[first - 2].text.size() + state_.messages[first - 1].text.size();
    if (total + pair_size > kMaxRequestText) break;
    total += pair_size;
    first -= 2;
  }
  auto messages = json::array();
  for (size_t i = first; i < state_.messages.size(); ++i) {
    const auto& item = state_.messages[i];
    messages.push_back({{"role", item.role}, {"text", item.text}});
  }
  messages.push_back({{"role", "user"}, {"text", text}});
  state_.messages.push_back({"user", std::move(text)});
  chat_endpoint_ = endpoint_;
  chat_ = Request(chat_endpoint_, "chat", json{{"messages", std::move(messages)}});
  state_.sending = true;
  return true;
}

bool SupportAi::StartLive() {
  if (!Available() || state_.live || live_request_.valid()) return false;
  state_.error.clear();
  state_.live = true;
  state_.muted = false;
  live_endpoint_ = endpoint_;
  operation_ = Operation::start;
  live_request_ = Request(live_endpoint_, "live/start", json::object());
  return true;
}

void SupportAi::StopDevices() {
  capture_.Stop();
  if (playback_) SDL_DestroyAudioStream(playback_);
  playback_ = nullptr;
  pending_pcm_.clear();
}

void SupportAi::StopLive() {
  state_.live = false;
  state_.muted = false;
  StopDevices();
  if (live_request_.valid() || session_id_.empty()) return;
  operation_ = Operation::stop;
  live_request_ = Request(live_endpoint_, "live/stop", json{{"session_id", std::exchange(session_id_, {})}});
}

void SupportAi::ToggleMute() {
  if (!state_.live) return;
  state_.muted = !state_.muted;
  pending_pcm_.clear();
  if (state_.muted) {
    capture_.Stop();
  } else if (playback_ && !capture_.Start()) {
    state_.error = "Microphone is unavailable.";
    StopLive();
  }
}

void SupportAi::TickLiveResponse() {
  if (!Ready(live_request_)) return;
  const auto reply = Result(live_request_);
  if (operation_ == Operation::stop) return;
  if (operation_ == Operation::start && reply.is_object()) {
    const auto id = reply.find("session_id");
    if (id != reply.end() && id->is_string() && id->get_ref<const std::string&>().size() <= 256)
      session_id_ = id->get<std::string>();
  }
  if (!state_.live) {
    StopLive();
    return;
  }
  if (!reply.is_object() || session_id_.empty()) {
    state_.error = "AI voice service is unavailable.";
    StopLive();
    return;
  }
  if (operation_ == Operation::start) {
    SDL_AudioSpec format{};
    format.freq = 24000;
    format.channels = 1;
    format.format = SDL_AUDIO_S16LE;
    playback_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
    if (!playback_ || !SDL_ResumeAudioStreamDevice(playback_) || (!state_.muted && !capture_.Start())) {
      state_.error = "Microphone or playback is unavailable.";
      StopLive();
      return;
    }
    exchange_at_ = {};
    return;
  }
  if (reply.value("interrupted", json{}) == true) SDL_ClearAudioStream(playback_);
  const auto audio = reply.find("audio");
  if (audio == reply.end() || !audio->is_string()) return;
  const auto pcm = Decode(audio->get_ref<const std::string&>());
  if (pcm.empty()) return;
  if (SDL_GetAudioStreamQueued(playback_) + pcm.size() > kMaxPlaybackBytes)
    SDL_ClearAudioStream(playback_);
  SDL_PutAudioStreamData(playback_, pcm.data(), pcm.size());
}

void SupportAi::Tick() {
  TickStatus();
  if (Ready(chat_)) {
    const auto reply = Result(chat_);
    state_.sending = false;
    if (!discard_chat_reply_ && chat_endpoint_ == endpoint_) {
      const auto text = reply.find("reply");
      if (text != reply.end() && text->is_string() && !text->get_ref<const std::string&>().empty()) {
        auto answer = text->get<std::string>();
        if (answer.size() > kMaxText) {
          size_t end = kMaxText;
          while ((static_cast<unsigned char>(answer[end]) & 0xc0) == 0x80) --end;
          answer.resize(end);
        }
        state_.messages.push_back({"assistant", std::move(answer)});
        const size_t max_history = kMaxRequestMessages + 1;
        if (state_.messages.size() > max_history) state_.messages.erase(state_.messages.begin(), state_.messages.begin() + 2);
      } else {
        state_.messages.pop_back();
        state_.error = "AI chat service is unavailable.";
      }
    }
    discard_chat_reply_ = false;
  }
  TickLiveResponse();
  if (!state_.live || !playback_) return;
  if (!state_.muted && !capture_.Drain([this](const char* frame, size_t bytes) {
        // Capture is native-endian 48 kHz PCM. Average each group of three
        // samples when producing the 16 kHz little-endian Gemini Live input.
        for (size_t offset = 0; offset + 6 <= bytes; offset += 6) {
          int16_t samples[3];
          std::memcpy(samples, frame + offset, sizeof(samples));
          const uint16_t value = static_cast<uint16_t>((samples[0] + samples[1] + samples[2]) / 3);
          pending_pcm_.push_back(static_cast<char>(value & 0xff));
          pending_pcm_.push_back(static_cast<char>(value >> 8));
        }
        if (pending_pcm_.size() > kMaxCaptureBytes)
          pending_pcm_.erase(0, pending_pcm_.size() - kMaxCaptureBytes);
      })) {
    state_.error = "Microphone is unavailable.";
    StopLive();
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (live_request_.valid() || now < exchange_at_) return;
  exchange_at_ = now + 80ms;
  operation_ = Operation::exchange;
  live_request_ = Request(live_endpoint_, "live/exchange",
                            json{{"session_id", session_id_}, {"audio", Encode(pending_pcm_)}});
  pending_pcm_.clear();
}

}  // namespace crossdesk
