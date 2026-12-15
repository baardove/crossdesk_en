#include "runtime/gui_runtime.h"

#include <algorithm>
#include <protocol_version.h>
#include <string_view>
#include <utility>

#ifdef _WIN32
#include "platform/windows/unlock/windows_unlock.h"
#elif defined(__linux__) && !defined(__OHOS__)
#include "platform/linux/headless/headless_console.h"
#include "platform/linux/linux_unlock.h"
#endif
#include "runtime/peer_display_name.h"
#include "platform.h"
#include "rd_log.h"
#include "screen_lock.h"

namespace crossdesk {
void GuiRuntime::InitializeTrustedDevices(const std::filesystem::path& directory) {
  try {
    trusted_devices_ = std::make_unique<TrustedDevices>(
        directory, cache_path_, config_center_ && config_center_->IsTrustedDevicesOnly());
  } catch (const std::exception& error) {
    LOG_ERROR("Cannot load trusted devices: {}", error.what());
    // The independent persisted switch stays enabled on identity/store failure.
  }
}

bool GuiRuntime::TrustedControllerAllowed(const std::string& id) {
#ifdef _WIN32
  if (UsesHostMirror(id)) {
    std::lock_guard lock(local_host_state_mutex_);
    return mirrored_controllers_.contains(id);
  }
#endif
  if (!config_center_) return false;
  const bool trust_required = config_center_->IsTrustedDevicesOnly();
  const bool approval_required = RequiresHostApproval();
  if (!trust_required && !approval_required) return true;
  std::lock_guard lock(controller_trust_mutex_);
  const auto it = controller_trust_.find(id);
  if (it == controller_trust_.end()) return false;
  if (it->second.invalid || it->second.closing) return false;
  if (trust_required && !it->second.IsTrusted(trusted_devices_.get())) return false;
  if (approval_required && !it->second.approval_granted) return false;
  return true;
}

bool GuiRuntime::BeginControllerTrust(const std::string& id, PeerEventHandler* events) {
  if (!events->IsDirect() && UsesHostMirror(id)) return TrustedControllerAllowed(id);
  const bool trust_required = config_center_->IsTrustedDevicesOnly();
  const bool approval_required = RequiresHostApproval();
  // Direct IP admission already received a local decision on this channel.
  const bool approval_granted = events->DirectApprovalGranted();
  const bool required = trust_required || (approval_required && !approval_granted);
  std::lock_guard lock(controller_trust_mutex_);
  const auto previous = controller_trust_.find(id);
  // Non-connected statuses clear this state. Duplicate Connected notifications
  // in the same application session must not restart the challenge or timeout.
  if (previous != controller_trust_.end() && previous->second.events == events) {
    auto& state = previous->second;
    const bool trust_ok = !trust_required || state.IsTrusted(trusted_devices_.get());
    const bool approval_ok = !state.approval_required || state.approval_granted;
    const bool allowed = trust_ok && approval_ok && !state.approval_denied;
    state.pending = !allowed;
    return allowed;
  }
  ControllerTrust state;
  state.events = events;
#ifdef _WIN32
  state.locked_on_connect = windows_unlock::ConsoleLocked();
#elif defined(__linux__) && !defined(__OHOS__)
  state.locked_session = linux_unlock::CurrentLock().session;
  state.locked_on_connect = !state.locked_session.empty();
#endif
  state.pending = required;
  state.approval_required = approval_required;
  state.approval_granted = approval_granted;
  const auto now = std::chrono::steady_clock::now();
  state.deadline = now + std::chrono::seconds(10);
  state.approval_deadline = now + std::chrono::seconds(60);
  try {
    if (!trusted_devices_) {
      if (trust_required) {
        state.invalid = true;
        state.failure_reason = "identity_unavailable";
      }
    } else {
      state.nonce = TrustedDevices::Nonce();
    }
  } catch (...) {
    if (trust_required) {
      state.invalid = true;
      state.failure_reason = "challenge_generation_failed";
    }
  }
  controller_trust_[id] = std::move(state);
  return !required;
}

void GuiRuntime::ForgetControllerTrust(const std::string& id, PeerEventHandler* events) {
  std::lock_guard lock(controller_trust_mutex_);
  const auto it = controller_trust_.find(id);
  if (it != controller_trust_.end() && it->second.events == events)
    controller_trust_.erase(it);
}

int GuiRuntime::SendTrustMessage(const std::string& id, const nlohmann::json& message) {
  const auto text = message.dump();
  return WithController(id, [&](MiniRtcPeerPtr* peer, const std::string& wire) {
    return PeerSendReliableDataFrameToPeer(peer, text.data(), text.size(),
        control_data_label_.c_str(), wire.data(), wire.size());
  }, false);
}

nlohmann::json GuiRuntime::ParseLargeHostInfo(const char* data, size_t size) {
  // HostInfo carries trust and unlock capabilities alongside up to 32 displays
  // with 256 modes each. Keep unrelated control frames out of the larger budget.
  constexpr size_t kMaxHostInfoBytes = 512 * 1024;
  if (!data || size > kMaxHostInfoBytes ||
      std::string_view(data, size).find("\"host_info\"") == std::string_view::npos)
    return {};
  auto message = nlohmann::json::parse(data, data + size, nullptr, false);
  if (!message.is_object() ||
      message.value("type", nlohmann::json{}) != static_cast<int>(ControlType::host_infomation) ||
      !message.contains("host_info") || !message["host_info"].is_object())
    return {};
  return message;
}

bool GuiRuntime::HandleDeviceTrustMessage(const std::string& id, PeerEventHandler* events,
                                         const char* data, size_t size) {
  if (!data) return false;
  constexpr size_t kMaxTrustMessageBytes = 4096;
  const auto message = size > kMaxTrustMessageBytes
      ? ParseLargeHostInfo(data, size)
      : nlohmann::json::parse(data, data + size, nullptr, false);
  if (!message.is_object()) return false;
  const auto type_it = message.find("type");
  if (type_it == message.end()) return false;
  if (*type_it == static_cast<int>(ControlType::host_infomation)) {
    const bool linux_probe = message.value("linux_unlock_probe", nlohmann::json{}) == true;
    if (linux_probe || message.value("windows_unlock_probe", nlohmann::json{}) == true) {
      const auto session = FindRemoteSession(id);
      if (session && session->peer_events_.get() == events && session->CanPromptForSessionUnlock()) {
        // The first controller HostInfo may have arrived before the host's Connected callback.
        const auto hello = nlohmann::json{{"type", linux_probe ? unlock::kLinuxType : unlock::kWindowsType},
                                          {"op", "hello"}}.dump();
        const auto wire = events->WireId(id);
        PeerSendReliableDataFrameToPeer(session->peer_, hello.data(), hello.size(),
            control_data_label_.c_str(), wire.data(), wire.size());
      }
    }
    // Advertise through an existing message so disabled restrictions send no
    // unfamiliar protocol messages to legacy clients. Retain only bounded,
    // inert metadata until the connection's proof has been accepted.
    std::lock_guard lock(controller_trust_mutex_);
    const auto it = controller_trust_.find(id);
    if (it != controller_trust_.end() && it->second.events == events) {
      const auto capability = message.find("device_trust_version");
      if (capability != message.end() && *capability == 1) it->second.capable = true;
      int host_info_pv = protocol::kOriginalProtocolVersion;
      if (message.contains("host_info") && message["host_info"].is_object()) {
        const auto& hi = message["host_info"];
        host_info_pv =
            protocol::ReadOptionalVersion(hi, "protocol_version")
                .value_or(protocol::kOriginalProtocolVersion);
        it->second.controller_display_name = ReadPeerDisplayName(message);
      }
      it->second.protocols =
          protocol::NegotiateFromHostInfo(host_info_pv, message);
      if (it->second.pending) {
        it->second.early_host_info.assign(data, size);
        return true;
      }
    }
    return false;
  }
  if (!type_it->is_string()) return false;
  const auto type = type_it->get<std::string>();
  if (type == "host_approval_pending" || type == "host_approval_accepted" ||
      type == "host_approval_rejected") {
    if (message.contains("version") &&
        protocol::ReadOptionalVersion(message, "version").value_or(0) != 1) {
      return true;
    }
    const auto props = FindRemoteSession(id);
    if (props && !props->closing_ && props->peer_events_.get() == events) {
      if (type == "host_approval_pending") {
        const bool was_pending = props->host_approval_pending_.exchange(true);
        props->host_approval_rejected_.store(false);
        if (!was_pending) {
          // The host is now ready to display controller metadata.
          const auto info = BuildHostInformation(true,
              remote_display_settings_.GetResolutions(props->device_preference_key_)).dump();
          const auto wire = events->WireId(id);
          PeerSendReliableDataFrameToPeer(props->peer_, info.data(), info.size(),
              control_data_label_.c_str(), wire.data(), wire.size());
        }
      } else if (type == "host_approval_accepted") {
        props->host_approval_pending_.store(false);
      } else {
        props->host_approval_pending_.store(false);
        {
          std::lock_guard lock(props->host_approval_mutex_);
          props->host_approval_reject_reason_ = message.value("reason", "declined");
        }
        props->host_approval_rejected_.store(true);
      }
    }
    return true;
  }
  if (type.rfind("device_trust_", 0) != 0) return false;
  if (type == unlock::kWindowsType || type == unlock::kLinuxType) {
    try { HandleSessionUnlockMessage(id, events, message); }
    catch (const std::exception&) { /* Malformed or obsolete exchange. */ }
    return true;
  }
  if (type == "device_trust_rejected") {
    const auto props = FindRemoteSession(id);
    if (props && !props->closing_ && props->peer_events_.get() == events &&
        message.contains("reason") && message["reason"] == "public_key_not_trusted") {
      props->remote_trust_rejected_ = true;
      props->remote_close_pending_ = true;
    }
    return true;
  }
  if (!trusted_devices_) return true;
  try {
    if (type == "device_trust_challenge") {
      const auto props = FindRemoteSession(id);
      if (!props || props->closing_ || props->peer_events_.get() != events ||
          message.at("version") != 1) return true;
      const auto wire = events->WireId(id);
      auto response = trusted_devices_->Prove(message.at("nonce"),
          props->local_id_, GetHostName());
      response["supports_rejection_notice"] = true;
      if (props->CanPromptForSessionUnlock()) {
        std::lock_guard lock(props->unlock_.mutex);
        if (props->unlock_.step == unlock::Step::idle) {
          props->unlock_.expected_nonce = message.at("nonce").get<std::string>();
          response["windows_unlock_version"] = 2;
          response["windows_blank_password"] = true;
          response["linux_unlock_version"] = 1;
        }
      }
      const auto proof = response.dump();
      PeerSendReliableDataFrameToPeer(props->peer_, proof.data(), proof.size(),
          control_data_label_.c_str(), wire.data(), wire.size());
    } else if (type == "device_trust_proof") {
      std::lock_guard lock(controller_trust_mutex_);
      const auto it = controller_trust_.find(id);
      if (it == controller_trust_.end() || it->second.events != events) return true;
      auto& state = it->second;
      if (state.invalid || state.verified || std::chrono::steady_clock::now() >= state.deadline)
        return true;
      // Accept once per fresh challenge; malformed/replayed proofs grant nothing.
      TrustedDevices::ProofFailure failure;
      state.verified = TrustedDevices::Verify(message, state.nonce, &failure);
      state.supports_rejection_notice = state.verified &&
          message.contains("supports_rejection_notice") && message["supports_rejection_notice"] == true;
#ifdef _WIN32
      state.unlock_requested = state.locked_on_connect && state.verified && message.value("windows_unlock_version", 0) == 2;
      state.supports_blank_password = state.unlock_requested &&
          message.value("windows_blank_password", nlohmann::json{}) == true;
#elif defined(__linux__) && !defined(__OHOS__)
      state.unlock_requested = state.locked_on_connect && state.verified && message.value("linux_unlock_version", 0) == 1;
#endif
      if (!state.verified) {
        state.invalid = true;
        state.failure_reason = TrustedDevices::ProofFailureReason(failure);
      }
    }
  } catch (const std::exception&) {
    // Untrusted protocol input never escapes the transport callback.
  }
  return true;
}

void GuiRuntime::TickControllerTrust() {
  enum class Kind { Challenge, Admit, Reject, NotifyRejection, ApprovalPending, ApprovalReject, Close };
  struct Action {
    std::string id;
    PeerEventHandler* events;
    std::string nonce;
    Kind kind;
    std::string host_info;
    const char* rejection_reason = nullptr;
    int host_approval_version = protocol::kOriginalProtocolVersion;
  };
  std::vector<Action> actions;
  const auto now = std::chrono::steady_clock::now();
  const bool trust_required = config_center_ && config_center_->IsTrustedDevicesOnly();
  {
    std::lock_guard lock(controller_trust_mutex_);
    for (auto& [id, state] : controller_trust_) {
      if (UsesHostMirror(id) && state.events == peer_events_.get()) continue;
      if (state.closing) {
        if (state.rejection_close_at && now >= *state.rejection_close_at) {
          state.rejection_close_at.reset();
          actions.push_back({id, state.events, {}, Kind::Close, {}});
        }
        continue;
      }
      if (state.approval_required && !state.approval_granted) {
        if (!state.approval_denied && now >= state.approval_deadline) {
          state.approval_denied = true;
          state.approval_reject_reason = "timeout";
        }
        if (state.approval_denied) {
          state.closing = true;
          state.rejection_close_at = now + std::chrono::milliseconds(200);
          actions.push_back({id, state.events, {}, Kind::ApprovalReject, {},
                             state.approval_reject_reason,
                             state.protocols.host_approval});
          continue;
        }
        if (!state.approval_notified && state.protocols.host_approval >= 1) {
          state.approval_notified = true;
          actions.push_back({id, state.events, {}, Kind::ApprovalPending, {}, nullptr,
                             state.protocols.host_approval});
        }
      }
      const bool trusted = state.IsTrusted(trusted_devices_.get());
      if (trust_required && (state.invalid || (state.verified && !trusted) ||
                             (!state.verified && now >= state.deadline))) {
        const char* reason = state.invalid
            ? (state.failure_reason ? state.failure_reason : "invalid_proof")
            : (state.verified ? "public_key_not_trusted" : "proof_timeout");
        state.invalid = true;
        state.closing = true;
        // An unadmitted viewer that understands the notice will leave on receipt.
        // Bound the wait if the reliable frame or the viewer's close is lost.
        const bool notify = state.pending && state.verified && state.supports_rejection_notice;
        if (notify) state.rejection_close_at = now + std::chrono::seconds(2);
        actions.push_back({id, state.events, {}, notify ? Kind::NotifyRejection : Kind::Reject,
                           {}, reason});
      } else if (state.pending && (!trust_required || trusted) &&
                 (!state.approval_required || state.approval_granted)) {
        state.pending = false;
        actions.push_back({id, state.events, {}, Kind::Admit, std::exchange(state.early_host_info, {}), nullptr,
                           state.approval_required ? state.protocols.host_approval : 0});
      }
      if ((trust_required || state.capable) && !state.invalid && !state.verified &&
          now < state.deadline && now >= state.next_challenge) {
        state.next_challenge = now + std::chrono::seconds(1);
        actions.push_back({id, state.events, state.nonce, Kind::Challenge});
      }
    }
  }
  for (const auto& action : actions) {
    const auto events = ControllerEvents(action.id);
    if (!events || events.get() != action.events) continue;
    auto callback = events->EnterCallback();
    if (!callback) continue;
    if (action.kind == Kind::Close) {
      CloseServerController(action.id);
    } else if (action.kind == Kind::ApprovalReject) {
      LOG_WARN("Reject controller: host approval {}; id={}",
               action.rejection_reason ? action.rejection_reason : "declined",
               action.id);
      if (action.host_approval_version >= 1) {
        SendTrustMessage(action.id,
            {{"type", "host_approval_rejected"},
             {"version", action.host_approval_version},
             {"reason", action.rejection_reason ? action.rejection_reason : "declined"}});
      }
    } else if (action.kind == Kind::NotifyRejection || action.kind == Kind::Reject) {
      LOG_WARN("Reject controller: trusted device verification required; reason={}",
               action.rejection_reason);
      transfers_.Cancel(events.get(), action.id);
      remote_input_.Disconnect(action.id);
      if (action.kind == Kind::NotifyRejection) {
        SendTrustMessage(action.id, {{"type", "device_trust_rejected"},
                                     {"reason", action.rejection_reason}});
      } else {
        CloseServerController(action.id);
      }
    } else if (action.kind == Kind::ApprovalPending) {
      if (action.host_approval_version >= 1) {
        SendTrustMessage(action.id, {{"type", "host_approval_pending"},
                                     {"version", action.host_approval_version},
                                     {"timeout_sec", 60}});
      }
    } else if (action.kind == Kind::Admit) {
      if (action.host_approval_version >= 1) {
        SendTrustMessage(action.id, {{"type", "host_approval_accepted"},
                                     {"version", action.host_approval_version}});
      }
      events->ApplyConnectionStatus(MiniRtcConnectionConnected, action.id);
      if (!action.host_info.empty()) {
        const auto wire = events->WireId(action.id);
        PeerEventHandler::OnReceiveDataBuffer(action.host_info.data(), action.host_info.size(),
            wire.data(), wire.size(), control_data_label_.data(), control_data_label_.size(), events.get());
      }
    } else {
      SendTrustMessage(action.id, {{"type", "device_trust_challenge"},
          {"version", 1}, {"nonce", action.nonce}});
    }
  }
#if defined(_WIN32) || (defined(__linux__) && !defined(__OHOS__))
  TickSessionUnlock();
#endif
}

bool GuiRuntime::CanAdvertiseIdApproval(uint64_t generation) const {
#if defined(__linux__) && !defined(__OHOS__)
  if (HeadlessConsole::Instance().active()) return false;
#endif
  return generation != 0 && generation == registration_generation_ &&
         !unattended_host_ && !managed_host_frontend_ && !support_config_.enabled &&
         !support_config_.dedicated && config_center_ && !config_center_->IsIpDirectOnly() &&
         !config_center_->IsTrustedDevicesOnly();
}

bool GuiRuntime::CanPromptInteractiveApproval() {
  if (QueryScreenLock() != ScreenLockState::unlocked) return false;
  std::shared_lock lock(connection_status_mutex_);
  return std::none_of(connection_status_.begin(), connection_status_.end(), [](const auto& entry) {
    return entry.second == MiniRtcConnectionConnected;
  });
}

bool GuiRuntime::CanPromptIdApproval(uint64_t generation) {
  return signal_connected_ && CanAdvertiseIdApproval(generation) && CanPromptInteractiveApproval();
}

void GuiRuntime::ReceiveIdApproval(const nlohmann::json& message, uint64_t generation) {
  const auto id = message.find("request_id");
  if (id == message.end() || !id->is_string()) return;
  const auto& key = id->get_ref<const std::string&>();
  if (key.size() != 32 || !std::all_of(key.begin(), key.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
      })) return;

  std::lock_guard lock(id_approval_mutex_);
  if (message["type"] == "host_approval_cancel") {
    if (pending_id_approval_ && pending_id_approval_->registration_generation == generation &&
        pending_id_approval_->request_id == key)
      pending_id_approval_.reset();
    return;
  }

  if (!CanPromptIdApproval(generation)) return;
  const auto controller = message.find("controller_id");
  const auto expires = message.find("expires_in");
  if (controller == message.end() || !controller->is_string() ||
      expires == message.end() || !expires->is_number_integer() ||
      *expires != 60) return;
  const auto& viewer = controller->get_ref<const std::string&>();
  if (viewer.empty() || viewer.size() > 128 || !std::all_of(viewer.begin(), viewer.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
               (c >= 'A' && c <= 'Z') || c == '-';
      })) return;

  const auto now = std::chrono::steady_clock::now();
  if (pending_id_approval_ && pending_id_approval_->registration_generation == generation &&
      pending_id_approval_->deadline > now) return;
  pending_id_approval_ = IdApproval{key, viewer, generation, now + std::chrono::seconds(60)};
}

void GuiRuntime::CancelIdApproval(uint64_t generation) {
  std::lock_guard lock(id_approval_mutex_);
  if (pending_id_approval_ && pending_id_approval_->registration_generation == generation)
    pending_id_approval_.reset();
}

std::optional<GuiRuntime::PendingApprovalRequest> GuiRuntime::PendingIdApproval() {
  std::lock_guard lock(id_approval_mutex_);
  if (!pending_id_approval_) return std::nullopt;
  const auto now = std::chrono::steady_clock::now();
  const auto& request = *pending_id_approval_;
  if (!CanPromptIdApproval(request.registration_generation) || request.deadline <= now) {
    pending_id_approval_.reset();
    return std::nullopt;
  }
  PendingApprovalRequest result;
  result.remote_id = "approval/" + request.request_id;
  result.visible_remote_id = request.controller_id;
  result.temporary_remote_id = request.controller_id.starts_with("C-guest-");
  result.remaining_seconds = static_cast<int>(std::chrono::ceil<std::chrono::seconds>(
      request.deadline - now).count());
  return result;
}

void GuiRuntime::RespondIdApproval(const std::string& key, bool accept) {
  std::optional<IdApproval> request;
  {
    std::lock_guard lock(id_approval_mutex_);
    if (!pending_id_approval_ || key != "approval/" + pending_id_approval_->request_id) return;
    request = std::exchange(pending_id_approval_, std::nullopt);
  }
  if (!CanPromptIdApproval(request->registration_generation) ||
      request->deadline <= std::chrono::steady_clock::now()) return;
  const auto response = nlohmann::json{{"type", "host_approval_response"},
                                       {"request_id", request->request_id},
                                       {"accepted", accept}}.dump();
  SendRegistrationMessage(response.data(), response.size());
}

std::optional<GuiRuntime::PendingApprovalRequest> GuiRuntime::CurrentPendingApproval() {
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard lock(controller_trust_mutex_);
  for (const auto& [id, state] : controller_trust_) {
    if (state.closing || !state.approval_required || state.approval_granted ||
        state.approval_denied || now >= state.approval_deadline) {
      continue;
    }
    const auto remaining = std::chrono::duration_cast<std::chrono::seconds>(
        state.approval_deadline - now).count();
    PendingApprovalRequest req;
    req.remote_id = id;
    req.visible_remote_id = state.events->WireId(id);
    req.temporary_remote_id = state.events->IsDirect();
    if (!req.temporary_remote_id) {
      if (const auto suffix = req.visible_remote_id.find('@'); suffix != std::string::npos)
        req.visible_remote_id.erase(suffix);
      req.temporary_remote_id = req.visible_remote_id.starts_with("C-guest-");
      if (req.visible_remote_id.starts_with("C-")) req.visible_remote_id.erase(0, 2);
    }
    req.display_name = state.controller_display_name;
    req.remaining_seconds = static_cast<int>(std::max<int64_t>(0, remaining));
    return req;
  }
  return std::nullopt;
}

void GuiRuntime::RespondToHostApproval(const std::string& remote_id, bool accept) {
  bool found = false;
  {
    std::lock_guard lock(controller_trust_mutex_);
    auto it = controller_trust_.find(remote_id);
    if (it != controller_trust_.end()) {
      auto& state = it->second;
      if (!state.closing && state.approval_required &&
          !state.approval_granted && !state.approval_denied) {
        found = true;
        const bool expired = std::chrono::steady_clock::now() >= state.approval_deadline;
        if (accept && !expired) {
          state.approval_granted = true;
        } else {
          state.approval_denied = true;
          state.approval_reject_reason = expired ? "timeout" : "declined";
        }
      }
    }
  }
  if (found) TickControllerTrust();
}

std::optional<TrustedDevices::Device> GuiRuntime::VerifiedController(const std::string& id) {
  std::lock_guard lock(controller_trust_mutex_);
  const auto it = controller_trust_.find(id);
  return it == controller_trust_.end() || it->second.invalid
      ? std::nullopt : it->second.verified;
}
bool GuiRuntime::TrustController(const std::string& id, const std::string& expected_key) {
  if (!trusted_devices_ || !IsAuthorizedController(id)) return false;
  const auto device = VerifiedController(id);
  if (!device || device->public_key != expected_key) return false;
  return AddTrustedDevice(*device);
}
bool GuiRuntime::AddTrustedDevice(const TrustedDevices::Device& device) {
#ifdef _WIN32
  if (managed_host_frontend_) return SendLocalHostCommand({{"op", "trust_add"},
      {"key", device.public_key}, {"name", device.name}, {"device", device.device_id}});
#endif
  if (!trusted_devices_) return false;
  try { trusted_devices_->Add(device); }
  catch (const std::exception& error) { LOG_ERROR("Cannot trust device: {}", error.what()); return false; }
  // Local persistence completes before publishing. A shared-store failure
  // must not leave the in-memory trust list behind its own on-disk state.
  return PublishSharedIdentity();
}
bool GuiRuntime::RemoveTrustedDevice(const std::string& public_key) {
#ifdef _WIN32
  if (managed_host_frontend_) return SendLocalHostCommand({{"op", "trust_remove"}, {"key", public_key}});
#endif
  if (!trusted_devices_) return false;
  try { trusted_devices_->Remove(public_key); }
  catch (const std::exception& error) { LOG_ERROR("Cannot remove trusted device: {}", error.what()); return false; }
  TickControllerTrust();
  return PublishSharedIdentity();
}
}  // namespace crossdesk
