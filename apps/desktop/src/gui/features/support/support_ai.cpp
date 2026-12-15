#include "features/support/support_ai.h"
#include "features/support/gemini_live_protocol.h"

#include <websocketpp/client.hpp>
#include <websocketpp/config/asio_client.hpp>
#include <asio/ssl/host_name_verification.hpp>
#include <asio/steady_timer.hpp>

#include <SDL3/SDL_audio.h>
#include <httplib.h>
#include <openssl/evp.h>
#include <openssl/err.h>
#include <openssl/crypto.h>
#ifdef _WIN32
#include <wincrypt.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>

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

std::string Decode(std::string_view encoded, size_t max_bytes = kMaxPlaybackBytes) {
  if (encoded.empty() || encoded.size() % 4 || encoded.size() > (max_bytes + 2) / 3 * 4) return {};
  const size_t padding = encoded.ends_with("==") ? 2 : encoded.ends_with('=') ? 1 : 0;
  std::string decoded(encoded.size() / 4 * 3, '\0');
  const int length = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(decoded.data()),
      reinterpret_cast<const unsigned char*>(encoded.data()), encoded.size());
  if (length < static_cast<int>(padding) || (length - padding) % 2 != 0 ||
      length - padding > max_bytes)
    return {};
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

class SupportAi::GeminiSocket {
 public:
  struct AudioState {
    bool ready = false, interrupted = false;
    std::string pcm;
  };

  GeminiSocket(std::string key, std::string model, std::string voice)
      : worker_([this, key = std::move(key), model = std::move(model),
                 voice = std::move(voice)]() mutable {
          try { Run(key, model, voice); } catch (...) { /* UI receives a credential-free error. */ }
          OPENSSL_cleanse(key.data(), key.size());
          finished_ = true;
        }) {}
  ~GeminiSocket() {
    Stop();
    worker_.join();
  }

  void Stop() { stop_ = true; }
  bool Finished() const { return finished_; }

  void Mute(bool muted) {
    std::lock_guard lock(mutex_);
    muted_ = muted;
    if (muted) {
      input_.clear();
      end_audio_ = true;
    }
  }

  void Submit(std::string_view pcm) {
    std::lock_guard lock(mutex_);
    if (muted_ || stop_) return;
    input_ += pcm;
    if (input_.size() > kMaxCaptureBytes)
      input_.erase(0, input_.size() - kMaxCaptureBytes);
  }

  AudioState TakeAudio() {
    std::lock_guard lock(mutex_);
    return {ready_, std::exchange(interrupted_, false), std::exchange(output_, {})};
  }

 private:
  using Client = websocketpp::client<websocketpp::config::asio_tls_client>;
  using Handle = websocketpp::connection_hdl;
  using Error = websocketpp::lib::error_code;

  static std::shared_ptr<asio::ssl::context> TlsContext() {
    auto tls = std::make_shared<asio::ssl::context>(asio::ssl::context::tls_client);
    if (SSL_CTX_set_min_proto_version(tls->native_handle(), TLS1_2_VERSION) != 1)
      return {};
    tls->set_verify_mode(asio::ssl::verify_peer);
    tls->set_verify_callback(asio::ssl::host_name_verification(gemini_live::kHost));
    asio::error_code ignored;
    tls->set_default_verify_paths(ignored);
#ifdef _WIN32
    if (auto roots = CertOpenSystemStoreW(0, L"ROOT")) {
      PCCERT_CONTEXT certificate = nullptr;
      auto* store = SSL_CTX_get_cert_store(tls->native_handle());
      while ((certificate = CertEnumCertificatesInStore(roots, certificate))) {
        const unsigned char* bytes = certificate->pbCertEncoded;
        auto* root = d2i_X509(nullptr, &bytes, certificate->cbCertEncoded);
        if (root) {
          X509_STORE_add_cert(store, root);
          X509_free(root);
        }
      }
      CertCloseStore(roots, 0);
    }
    ERR_clear_error();
#else
    for (const char* path : {"/etc/ssl/certs/ca-certificates.crt",
                             "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem"}) {
      std::error_code status;
      if (!std::filesystem::exists(path, status)) continue;
      tls->load_verify_file(path, ignored);
      if (!ignored) break;
    }
#endif
    return tls;
  }

  void Run(const std::string& key, const std::string& model, const std::string& voice) {
    if (stop_) return;
    using websocketpp::frame::opcode::text;
    auto tls = TlsContext();
    if (!tls || stop_) return;
    Client client;
    client.clear_access_channels(websocketpp::log::alevel::all);
    client.clear_error_channels(websocketpp::log::elevel::all);
    client.init_asio();
    client.set_open_handshake_timeout(8000);
    client.set_close_handshake_timeout(1000);
    client.set_max_message_size(kMaxResponse);
    client.set_tls_init_handler([tls](Handle) { return tls; });
    asio::steady_timer timer(client.get_io_service());
    const auto setup_deadline = std::chrono::steady_clock::now() + 12s;
    bool opened = false, setup = false, closing = false, audio_sent = false;
    Error error;
    auto connection = client.get_connection(std::string(gemini_live::kEndpoint) + "?key=" + key, error);
    if (error) return;
    const auto handle = connection->get_handle();

    const auto send = [&](const json& payload) {
      Error send_error;
      client.send(handle, payload.dump(), text, send_error);
      if (send_error) client.stop();
      return !send_error;
    };
    const auto close = [&] {
      closing = true;
      Error close_error;
      if (opened) client.close(handle, websocketpp::close::status::normal, "", close_error);
      if (!opened || close_error) client.stop();
    };
    connection->set_fail_handler([&](Handle) { client.stop(); });
    connection->set_close_handler([&](Handle) { client.stop(); });
    connection->set_open_handler([&](Handle) {
      opened = true;
      if (stop_) close();
      else send(gemini_live::Setup(model, voice));
    });
    connection->set_message_handler([&](Handle, const Client::message_ptr& message) {
      if (closing || stop_) return;
      const auto result = json::parse(message->get_payload(), nullptr, false);
      const auto frame = gemini_live::Read(result);
      if (result.is_discarded() || frame.closed) {
        close();
        return;
      }
      if (frame.ready) setup = true;
      if (!setup) return;
      std::lock_guard lock(mutex_);
      ready_ = true;
      if (frame.interrupted) {
        output_.clear();
        interrupted_ = true;
      }
      for (const auto encoded : frame.audio) {
        output_ += Decode(encoded, 65536);
        if (output_.size() > kMaxPlaybackBytes)
          output_.erase(0, output_.size() - kMaxPlaybackBytes);
      }
    });

    std::function<void(const asio::error_code&)> pump;
    pump = [&](const asio::error_code& timer_error) {
      if (timer_error || closing) return;
      if (stop_ || (!setup && std::chrono::steady_clock::now() >= setup_deadline)) {
        close();
        return;
      }
      if (setup) {
        std::lock_guard lock(mutex_);
        if (!stop_ && end_audio_) {
          if (audio_sent && !send(gemini_live::EndAudio())) return;
          audio_sent = false;
          end_audio_ = false;
        }
        if (!stop_ && !muted_ && !input_.empty() &&
            connection->get_buffered_amount() < kMaxCaptureBytes * 2) {
          if (!send(gemini_live::Audio(Encode(std::exchange(input_, {}))))) return;
          audio_sent = true;
        }
      }
      timer.expires_after(40ms);
      timer.async_wait(pump);
    };
    client.connect(connection);
    pump({});
    client.run();
  }

  std::mutex mutex_;
  std::atomic<bool> stop_{false}, finished_{false};
  bool ready_ = false, muted_ = false, end_audio_ = false, interrupted_ = false;
  std::string input_, output_;
  std::thread worker_;
};

SupportAi::SupportAi() = default;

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
  gemini_socket_.reset();
  OPENSSL_cleanse(gemini_key_.data(), gemini_key_.size());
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

void SupportAi::ConfigureGeminiLive(std::string key, std::string model, std::string voice) {
  if (!gemini_live::ValidKey(key)) key.clear();
  model = gemini_live::NormalizeModel(model);
  const bool key_changed = gemini_key_ != key;
  if (!key_changed && gemini_model_ == model && gemini_voice_ == voice) return;
  if (key_changed) {
    if (gemini_socket_) StopLive();
    OPENSSL_cleanse(gemini_key_.data(), gemini_key_.size());
    gemini_key_ = std::move(key);
  }
  gemini_model_ = std::move(model);
  gemini_voice_ = std::move(voice);
  if (!state_.live) state_.error.clear();
}

bool SupportAi::LiveAvailable() const {
  if (!endpoint_.origin.empty()) return Available();
  return !gemini_key_.empty() && !gemini_model_.empty() && gemini_live::ValidVoice(gemini_voice_);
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
  if (!LiveAvailable() || state_.live || live_request_.valid() || gemini_socket_)
    return false;
  state_.error.clear();
  state_.live = true;
  state_.muted = false;
  if (endpoint_.origin.empty()) {
    try {
      gemini_socket_ = std::make_unique<GeminiSocket>(gemini_key_, gemini_model_, gemini_voice_);
    } catch (...) {
      state_.error = "Could not start Gemini Live.";
      StopLive();
      return false;
    }
    return true;
  }
  live_endpoint_ = endpoint_;
  operation_ = Operation::start;
  live_request_ = Request(live_endpoint_, "live/start", json::object());
  return true;
}

bool SupportAi::StartDevices() {
  SDL_AudioSpec format{};
  format.freq = 24000;
  format.channels = 1;
  format.format = SDL_AUDIO_S16LE;
  playback_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
  if (playback_ && SDL_ResumeAudioStreamDevice(playback_) && (state_.muted || capture_.Start()))
    return true;
  state_.error = "Microphone or playback is unavailable.";
  StopLive();
  return false;
}

void SupportAi::PlayAudio(std::string_view pcm, bool interrupted) {
  if (!playback_) return;
  if (interrupted || SDL_GetAudioStreamQueued(playback_) + pcm.size() > kMaxPlaybackBytes)
    SDL_ClearAudioStream(playback_);
  if (!pcm.empty()) SDL_PutAudioStreamData(playback_, pcm.data(), pcm.size());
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
  if (gemini_socket_) gemini_socket_->Stop();
  StopDevices();
  if (live_request_.valid() || session_id_.empty()) return;
  operation_ = Operation::stop;
  live_request_ = Request(live_endpoint_, "live/stop", json{{"session_id", std::exchange(session_id_, {})}});
}

void SupportAi::ToggleMute() {
  if (!state_.live) return;
  state_.muted = !state_.muted;
  pending_pcm_.clear();
  if (gemini_socket_) gemini_socket_->Mute(state_.muted);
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
    if (StartDevices()) exchange_at_ = {};
    return;
  }
  const auto audio = reply.find("audio");
  const auto pcm = audio != reply.end() && audio->is_string()
      ? Decode(audio->get_ref<const std::string&>()) : std::string{};
  PlayAudio(pcm, reply.value("interrupted", json{}) == true);
}

void SupportAi::TickGeminiLive() {
  if (!gemini_socket_) return;
  if (gemini_socket_->Finished()) {
    gemini_socket_.reset();
    if (state_.live) {
      state_.error = playback_ ? "Gemini Live disconnected." : "Could not connect to Gemini Live.";
      StopLive();
    }
    return;
  }
  if (!state_.live) return;
  const auto audio = gemini_socket_->TakeAudio();
  if (!audio.ready || (!playback_ && !StartDevices())) return;
  PlayAudio(audio.pcm, audio.interrupted);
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
  TickGeminiLive();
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
  if (gemini_socket_) {
    if (!pending_pcm_.empty()) gemini_socket_->Submit(std::exchange(pending_pcm_, {}));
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
