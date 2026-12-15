#ifndef CROSSDESK_CONNECTION_AUTH_STATE_H_
#define CROSSDESK_CONNECTION_AUTH_STATE_H_

#include <chrono>
#include <mutex>
#include <string_view>

#include <minirtc.h>
#include <nlohmann/json.hpp>

namespace crossdesk {

// One remote session's password prompt and server-requested retry delay.
// Signaling callbacks and the UI access a single synchronized snapshot.
class ConnectionAuthState {
 public:
  using Clock = std::chrono::steady_clock;
  struct Snapshot {
    bool password_required = false;
    bool approval_available = false;
    const char* approval_error = nullptr;
    bool validating = false;
    bool awaiting_handshake = false;
    bool checking_delivery = false, received = false, unresponsive = false;
    bool incorrect_password = false;
    MiniRtcJoinFailureKind error = MiniRtcJoinFailureKindUnknown;
    int retry_after = 0;
  };

  bool Begin(std::string_view password, Clock::time_point now = Clock::now()) {
    std::lock_guard lock(mutex_);
    if (retry_at_ > now) return false;
    state_ = {};
    retry_at_ = {};
    state_.password_required = password.empty();
    state_.validating = !password.empty();
    return state_.validating;
  }

  bool BeginHandshake(Clock::time_point now = Clock::now()) {
    std::lock_guard lock(mutex_);
    if (retry_at_ > now) return false;
    state_ = {};
    retry_at_ = {};
    state_.awaiting_handshake = true;
    state_.validating = true;
    return true;
  }

  void Rejected(const nlohmann::json& reply,
                Clock::time_point now = Clock::now()) {
    const auto message = reply.dump();
    const auto failure = MiniRtcParseJoinFailure(message.data(), message.size());
    std::lock_guard lock(mutex_);
    const bool was_handshake = state_.awaiting_handshake;
    state_ = {};
    state_.error = failure.kind;
    const auto code = reply.find("error_code");
    const std::string_view error_code = code != reply.end() && code->is_string()
        ? std::string_view(code->get_ref<const std::string&>()) : std::string_view{};
    state_.unresponsive = error_code == "REMOTE_UNRESPONSIVE";
    if (error_code == "APPROVAL_DECLINED")
      state_.approval_error = "The remote user declined the connection request.";
    else if (error_code == "APPROVAL_TIMEOUT")
      state_.approval_error = "The remote user did not answer the connection request in time.";
    else if (error_code == "APPROVAL_UNAVAILABLE")
      state_.approval_error = "Approval is unavailable. Connect with a password or try again later.";
    else if (error_code == "APPROVAL_BUSY")
      state_.approval_error = "The remote device is already handling a connection request.";
    else if (error_code == "APPROVAL_RATE_LIMITED")
      state_.approval_error = "Too many connection requests. Try again later.";
    state_.incorrect_password =
        !was_handshake &&
        failure.kind == MiniRtcJoinFailureKindAuthenticationFailed;
    state_.password_required =
        failure.kind == MiniRtcJoinFailureKindAuthenticationFailed ||
        failure.kind == MiniRtcJoinFailureKindPasswordRequired;
    const auto approval = reply.find("approval_available");
    state_.approval_available =
        failure.kind == MiniRtcJoinFailureKindPasswordRequired &&
        approval != reply.end() && approval->is_boolean() && approval->get<bool>();
    auto retry_after = failure.retry_after;
    if (error_code == "APPROVAL_RATE_LIMITED") {
      const auto delay = reply.find("retry_after");
      if (delay != reply.end() && delay->is_number_integer() && *delay > 0 && *delay <= 600)
        retry_after = delay->get<int>();
    }
    retry_at_ = now + std::chrono::seconds(retry_after);
  }

  bool ConsumeApproval(Clock::time_point now = Clock::now()) {
    std::lock_guard lock(mutex_);
    if (!state_.approval_available || retry_at_ > now) return false;
    state_.approval_available = false;
    return true;
  }

  void Delivery(bool received) {
    std::lock_guard lock(mutex_);
    state_.checking_delivery = !received;
    state_.received = received;
  }

  void Complete() {
    std::lock_guard lock(mutex_);
    state_.validating = false;
    state_.awaiting_handshake = false;
  }

  Snapshot Get(Clock::time_point now = Clock::now()) const {
    std::lock_guard lock(mutex_);
    auto snapshot = state_;
    if (retry_at_ > now) {
      snapshot.retry_after = static_cast<int>(
          std::chrono::ceil<std::chrono::seconds>(retry_at_ - now).count());
    }
    return snapshot;
  }

 private:
  mutable std::mutex mutex_;
  Snapshot state_;
  Clock::time_point retry_at_{};
};

}  // namespace crossdesk

#endif
