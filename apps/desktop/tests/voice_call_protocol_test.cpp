#include "../src/gui/runtime/voice_call_protocol.h"

#include <cassert>
#include <string>

using namespace crossdesk::voice;

int main() {
  Token token{};
  token.front() = 'a';
  token.back() = 'z';
  const auto packet = [&](Message message, std::string_view payload = {}) {
    std::string data(kMagic);
    data.push_back(static_cast<char>(message));
    data.append(token.data(), token.size());
    data.append(payload);
    return data;
  };

  for (const auto message : {Message::invite, Message::accept, Message::end, Message::heartbeat}) {
    const auto data = packet(message);
    const auto parsed = Read(data, true);
    assert(parsed && parsed->message == message && parsed->token == token && parsed->audio.empty());
    assert(!Read(data, false));
    assert(!Read(data + "extra", true));
    assert(!Read(std::string_view(data).substr(0, data.size() - 1), true));
  }
  const auto max_packet = packet(Message::audio, std::string(kMaxAudioBytes, 'a'));
  const auto parsed = Read(max_packet, false);
  assert(parsed && parsed->audio.size() == kMaxAudioBytes);
  assert(!Read(max_packet, true));
  assert(!Read(max_packet + "b", false));
  assert(!Read(packet(Message::audio), false));
  assert(!Read(packet(static_cast<Message>(255)), true));
  token.fill(0);
  assert(!Read(packet(Message::invite), true));
}
