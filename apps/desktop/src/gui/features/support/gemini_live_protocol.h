#ifndef CROSSDESK_GEMINI_LIVE_PROTOCOL_H_
#define CROSSDESK_GEMINI_LIVE_PROTOCOL_H_

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace crossdesk::gemini_live {
inline constexpr char kHost[] = "generativelanguage.googleapis.com";
inline constexpr char kEndpoint[] =
    "wss://generativelanguage.googleapis.com/ws/"
    "google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent";
inline constexpr char kDefaultModel[] = "gemini-4-live";
inline constexpr std::array<std::string_view, 30> kVoices{
    "Achernar", "Achird", "Algenib", "Algieba", "Alnilam", "Aoede", "Autonoe",
    "Callirrhoe", "Charon", "Despina", "Enceladus", "Erinome", "Fenrir", "Gacrux",
    "Iapetus", "Kore", "Laomedeia", "Leda", "Orus", "Puck", "Pulcherrima",
    "Rasalgethi", "Sadachbia", "Sadaltager", "Schedar", "Sulafat", "Umbriel",
    "Vindemiatrix", "Zephyr", "Zubenelgenubi"};
inline constexpr char kInputMime[] = "audio/pcm;rate=16000";
inline constexpr char kOutputMime[] = "audio/pcm;rate=24000";

inline bool ValidKey(std::string_view key) {
  return !key.empty() && key.size() <= 256 &&
      key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                            "0123456789._-") == std::string_view::npos;
}

inline std::string NormalizeModel(std::string_view model) {
  constexpr std::string_view whitespace = " \t\n\r\f\v";
  const auto first = model.find_first_not_of(whitespace);
  if (first == std::string_view::npos) return kDefaultModel;
  model = model.substr(first, model.find_last_not_of(whitespace) - first + 1);
  constexpr std::string_view prefix = "models/";
  if (model.starts_with(prefix)) model.remove_prefix(prefix.size());
  constexpr std::string_view id_chars =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
  if (model.empty() || model.size() > 128 ||
      model.find_first_of(id_chars) == std::string_view::npos ||
      model.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                              "0123456789._-") != std::string_view::npos) return {};
  return std::string(model);
}

inline bool ValidVoice(std::string_view voice) {
  return voice.empty() ||
      (voice.size() <= 128 &&
       voice.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                           "0123456789") != std::string_view::npos &&
       voice.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                               "0123456789._-") == std::string_view::npos);
}

inline nlohmann::json Setup(std::string_view model = kDefaultModel, std::string_view voice = {}) {
  using nlohmann::json;
  const auto id = NormalizeModel(model);
  if (id.empty() || !ValidVoice(voice)) return {};
  json generation_config = {{"responseModalities", json::array({"AUDIO"})}};
  if (!voice.empty()) {
    generation_config["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"] = voice;
  }
  const json instruction = {
      {"text", "You are the CrossDesk voice assistant. Offer concise guidance. "
               "You do not have access to the user's desktop or tools."}
  };
  return {{"setup", {
      {"model", "models/" + id},
      {"generationConfig", generation_config},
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
