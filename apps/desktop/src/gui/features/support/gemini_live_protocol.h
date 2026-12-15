#ifndef CROSSDESK_GEMINI_LIVE_PROTOCOL_H_
#define CROSSDESK_GEMINI_LIVE_PROTOCOL_H_

#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace crossdesk::gemini_live {
inline constexpr char kHost[] = "generativelanguage.googleapis.com";
inline constexpr char kEndpoint[] =
    "wss://generativelanguage.googleapis.com/ws/"
    "google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent";
inline constexpr char kModel[] = "models/gemini-4-live";
inline constexpr char kInputMime[] = "audio/pcm;rate=16000";
inline constexpr char kOutputMime[] = "audio/pcm;rate=24000";

inline bool ValidKey(std::string_view key) {
  return !key.empty() && key.size() <= 256 &&
      key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                            "0123456789_-") == std::string_view::npos;
}

inline nlohmann::json Setup() {
  using nlohmann::json;
  const json instruction = {
      {"text", "You are the CrossDesk voice assistant. Offer concise guidance. "
               "You do not have access to the user's desktop or tools."}
  };
  return {{"setup", {
      {"model", kModel},
      {"generationConfig", {{"responseModalities", json::array({"AUDIO"})}}},
      {"systemInstruction", {{"parts", json::array({instruction})}}}
  }}};
}

inline nlohmann::json Audio(std::string_view encoded_pcm) {
  return {{"realtimeInput", {{"audio", {{"data", encoded_pcm}, {"mimeType", kInputMime}}}}}};
}

inline nlohmann::json EndAudio() {
  return {{"realtimeInput", {{"audioStreamEnd", true}}}};
}

struct Frame {
  bool ready = false, interrupted = false, closed = false;
  std::vector<std::string_view> audio;
};

// Audio views refer to the parsed message, owned by the websocket callback.
inline Frame Read(const nlohmann::json& message) {
  Frame result;
  if (!message.is_object()) return result;
  result.ready = message.contains("setupComplete") && message["setupComplete"].is_object();
  result.closed = message.contains("goAway") || message.contains("error");
  const auto content = message.find("serverContent");
  if (content == message.end() || !content->is_object()) return result;
  const auto interrupted = content->find("interrupted");
  result.interrupted = interrupted != content->end() && *interrupted == true;
  const auto turn = content->find("modelTurn");
  if (turn == content->end() || !turn->is_object()) return result;
  const auto parts = turn->find("parts");
  if (parts == turn->end() || !parts->is_array()) return result;
  for (const auto& part : *parts) {
    if (!part.is_object()) continue;
    const auto inline_data = part.find("inlineData");
    if (inline_data == part.end() || !inline_data->is_object()) continue;
    const auto mime = inline_data->find("mimeType");
    const auto bytes = inline_data->find("data");
    if (mime != inline_data->end() && *mime == kOutputMime &&
        bytes != inline_data->end() && bytes->is_string())
      result.audio.push_back(bytes->get_ref<const std::string&>());
  }
  return result;
}
}  // namespace crossdesk::gemini_live

#endif
