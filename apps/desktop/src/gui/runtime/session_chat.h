#ifndef CROSSDESK_SESSION_CHAT_H_
#define CROSSDESK_SESSION_CHAT_H_

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace crossdesk::chat {
inline constexpr std::string_view kMagic = "CrossDeskChat/1\n";
inline constexpr std::size_t kMaxTextBytes = 2048;
inline constexpr std::size_t kMaxMessages = 100;
inline constexpr std::size_t kMaxConversations = 32;
inline constexpr unsigned kMaxIncomingPerSecond = 16;

struct Message {
  std::string text;
  bool outgoing;
  bool operator==(const Message&) const = default;
};

struct Status {
  bool available = false;
  std::vector<Message> messages;
  uint64_t received = 0;
  uint64_t generation = 0;
  uint64_t revision = 0;
};

inline bool ValidText(std::string_view text) {
  if (text.empty() || text.size() > kMaxTextBytes ||
      text.find_first_not_of(" \t\r\n") == std::string_view::npos ||
      std::any_of(text.begin(), text.end(), [](unsigned char ch) {
        return (ch < 0x20 && ch != '\t' && ch != '\n' && ch != '\r') || ch == 0x7f;
      }))
    return false;
  try {
    // Strict JSON serialization validates the UTF-8 scalar encoding.
    (void)nlohmann::json(text).dump();
    return true;
  } catch (const nlohmann::json::type_error&) {
    return false;
  }
}

// Transcript state is memory-only. The transport owner serializes access.
class Conversation {
 public:
  explicit Conversation(uint64_t generation) : generation_(generation) {}
  uint64_t Generation() const { return generation_; }

  Status Snapshot(bool with_messages) const {
    Status result{true, {}, received_, generation_, revision_};
    if (with_messages) result.messages.assign(messages_.begin(), messages_.end());
    return result;
  }

  void Append(std::string_view text, bool outgoing) {
    if (!outgoing) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= next_window_) {
        next_window_ = now + std::chrono::seconds(1);
        window_count_ = 0;
      }
      if (window_count_ >= kMaxIncomingPerSecond) return;
      ++window_count_;
      ++received_;
    }
    if (messages_.size() == kMaxMessages) messages_.pop_front();
    messages_.push_back({std::string(text), outgoing});
    ++revision_;
  }

 private:
  const uint64_t generation_;
  uint64_t received_ = 0, revision_ = 0;
  std::chrono::steady_clock::time_point next_window_{};
  unsigned window_count_ = 0;
  std::deque<Message> messages_;
};
}  // namespace crossdesk::chat

#endif
