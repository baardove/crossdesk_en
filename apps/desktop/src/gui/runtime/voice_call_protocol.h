#ifndef CROSSDESK_VOICE_CALL_PROTOCOL_H
#define CROSSDESK_VOICE_CALL_PROTOCOL_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace crossdesk::voice {

using Token = std::array<char, 16>;
enum class Message : uint8_t { invite = 1, accept, end, heartbeat, audio };
inline constexpr std::string_view kMagic{"CDV\1", 4};
inline constexpr size_t kHeaderBytes = kMagic.size() + 1 + Token{}.size();
inline constexpr size_t kMaxAudioBytes = 1275;

struct Packet {
  Message message;
  Token token;
  std::string_view audio;
};

inline std::optional<Packet> Read(std::string_view data, bool reliable) {
  if (!data.starts_with(kMagic) || data.size() < kHeaderBytes) return {};
  const auto message = static_cast<Message>(data[kMagic.size()]);
  const auto payload = data.substr(kHeaderBytes);
  switch (message) {
    case Message::invite:
    case Message::accept:
    case Message::end:
    case Message::heartbeat:
      if (!reliable || !payload.empty()) return {};
      break;
    case Message::audio:
      if (reliable || payload.empty() || payload.size() > kMaxAudioBytes) return {};
      break;
    default:
      return {};
  }
  Token token;
  std::copy_n(data.data() + kMagic.size() + 1, token.size(), token.begin());
  if (token == Token{}) return {};
  return Packet{message, token, payload};
}

}  // namespace crossdesk::voice

#endif
