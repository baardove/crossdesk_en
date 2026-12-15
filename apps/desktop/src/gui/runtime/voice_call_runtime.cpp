#include "runtime/gui_runtime.h"

#include <cstdlib>
#include <openssl/rand.h>

#include "rd_log.h"
#include "screen_lock.h"

namespace crossdesk {
namespace {
using Clock = std::chrono::steady_clock;
using voice::Message;

constexpr auto kRingTimeout = std::chrono::seconds(30);
constexpr auto kPeerTimeout = std::chrono::seconds(8);
constexpr auto kHeartbeatInterval = std::chrono::seconds(2);
constexpr auto kLockInterval = std::chrono::milliseconds(500);
constexpr auto kConsentDelay = std::chrono::milliseconds(500);
constexpr size_t kMaxQueuedVoiceEvents = 48;
constexpr size_t kMaxQueuedAudioEvents = 16;
}  // namespace

bool GuiRuntime::VoiceSupported() const {
  return VoiceAudio::SupportsPlatform() && !unattended_host_ &&
         !std::getenv("CROSSDESK_HEADLESS_ACTIVE");
}

bool GuiRuntime::VoiceViewerAllowed(const std::shared_ptr<RemoteSession>& session) const {
  return VoiceSupported() && session && session->supports_voice_call_.load() &&
         session->peer_ && !session->closing_ && session->stream_window_open_ &&
         !session->view_only_ && !session->wall_managed_ &&
         session->connection_status_ == MiniRtcConnectionConnected;
}

bool GuiRuntime::VoiceHostAllowed(const VoiceEvent& event) {
  if (!VoiceSupported() || managed_host_frontend_ || !IsAuthorizedController(event.id)) return false;
  const auto source = event.source.lock();
  if (!source || !source->DataAllowed() || ControllerEvents(event.id) != source) return false;
  std::shared_lock lock(connection_status_mutex_);
  const auto epoch = controller_connection_epochs_.find(event.id);
  return epoch != controller_connection_epochs_.end() && epoch->second == event.epoch;
}

GuiRuntime::VoiceStatus GuiRuntime::VoiceFor(const std::string& id) {
  const auto session = FindRemoteSession(id);
  const bool current = voice_call_ && !voice_call_->host && session && voice_call_->id == session->remote_id_;
  return {current ? voice_phase_ : VoicePhase::idle, current ? voice_call_->id : std::string{},
          current && voice_muted_, current || (!voice_call_ && VoiceViewerAllowed(session))};
}

GuiRuntime::VoiceStatus GuiRuntime::HostVoice() {
  if (!voice_call_ || !voice_call_->host) return {};
  return {voice_confirm_unmute_ ? VoicePhase::incoming : voice_phase_,
          voice_call_->id, voice_muted_, true, voice_confirm_unmute_};
}

bool GuiRuntime::ReceiveVoicePacket(const std::string& id,
                                    const std::shared_ptr<PeerEventHandler>& source,
                                    bool host, bool reliable, std::string_view data) {
  if (!data.starts_with(voice::kMagic)) return false;
  if (!VoiceSupported() || id.empty() || id.size() > 256) return true;
  const auto packet = voice::Read(data, reliable);
  if (!packet || (host && managed_host_frontend_) ||
      (packet->message == Message::invite && !host)) return true;
  uint64_t epoch = 0;
  if (host) {
    if (!IsAuthorizedController(id) || ControllerEvents(id) != source) return true;
    std::shared_lock lock(connection_status_mutex_);
    const auto current = controller_connection_epochs_.find(id);
    if (current == controller_connection_epochs_.end()) return true;
    epoch = current->second;
  }
  if (packet->message == Message::audio && !voice_audio_active_.load()) return true;
  std::lock_guard lock(voice_events_mutex_);
  const size_t limit = packet->message == Message::audio ? kMaxQueuedAudioEvents : kMaxQueuedVoiceEvents;
  if (voice_events_.size() < limit)
    voice_events_.push_back({packet->message, packet->token, id, source, std::string(packet->audio), epoch, host});
  return true;
}

int GuiRuntime::SendVoicePacket(const VoiceEvent& target, Message message, std::string_view audio) {
  std::string bytes(voice::kMagic);
  bytes.reserve(voice::kHeaderBytes + audio.size());
  bytes.push_back(static_cast<char>(message));
  bytes.append(target.token.data(), target.token.size());
  bytes.append(audio);
  const auto source = target.source.lock();
  if (!source) return -1;
  const auto send = [&](MiniRtcPeerPtr* peer, const std::string& wire) {
    if (message == Message::audio)
      return MiniRtcSendDataFrameToPeer(peer, bytes.data(), bytes.size(), kDataStream, wire.data(), wire.size());
    return PeerSendReliableDataFrameToPeer(peer, bytes.data(), bytes.size(), kControlStream, wire.data(), wire.size());
  };
  if (target.host) {
    if (!VoiceHostAllowed(target)) return -1;
    return WithController(target.id, send);
  }
  const auto session = FindRemoteSession(target.id);
  if (!session || !session->peer_ || session->peer_events_ != source || !source->DataAllowed()) return -1;
  auto callback = source->EnterCallback();
  return callback ? send(session->peer_, source->WireId(target.id)) : -1;
}

void GuiRuntime::StartVoiceCall(const std::string& id) {
  const auto session = FindRemoteSession(id);
  if (support_config_.enabled || voice_call_ || !VoiceViewerAllowed(session) ||
      QueryScreenLock() != ScreenLockState::unlocked) return;
  VoiceEvent event{Message::invite, {}, session->remote_id_, session->peer_events_, {}, 0, false};
  if (RAND_bytes(reinterpret_cast<unsigned char*>(event.token.data()), event.token.size()) != 1 ||
      event.token == voice::Token{}) return;
  voice_call_ = std::move(event);
  voice_phase_ = VoicePhase::outgoing;
  voice_deadline_ = Clock::now() + kRingTimeout;
  if (SendVoicePacket(*voice_call_, Message::invite) != 0) ClearVoiceCall(false);
}

bool GuiRuntime::BeginVoiceAudio() {
  support_ai_.StopLive();
  StopMicrophone();
  {
    std::lock_guard lock(incoming_microphone_mutex_);
    if (incoming_microphone_request_ != 0) return false;
#ifdef _WIN32
    if (pending_microphone_) return false;
#endif
    voice_audio_active_.store(true);
  }
  if (!voice_audio_.Start()) {
    LOG_WARN("Voice audio could not start: {}", voice_audio_.error());
    voice_audio_active_.store(false);
    return false;
  }
  voice_phase_ = VoicePhase::active;
  const auto now = Clock::now();
  voice_deadline_ = now + kPeerTimeout;
  voice_heartbeat_ = now + kHeartbeatInterval;
  voice_lock_check_ = now + kLockInterval;
  return true;
}

void GuiRuntime::AcceptVoiceCall() {
  if (!voice_call_ || Clock::now() < voice_confirm_after_) return;
  if (voice_confirm_unmute_) {
    if (Clock::now() >= voice_confirm_deadline_ || voice_phase_ != VoicePhase::active ||
        !VoiceHostAllowed(*voice_call_) || QueryScreenLock() != ScreenLockState::unlocked) return;
    if (!voice_audio_.SetMuted(false)) {
      ClearVoiceCall(true);
      return;
    }
    voice_muted_ = false;
    voice_confirm_unmute_ = false;
    voice_ringing_.store(false);
    return;
  }
  if (voice_phase_ != VoicePhase::incoming) return;
  if (Clock::now() >= voice_deadline_ || QueryScreenLock() != ScreenLockState::unlocked ||
      !VoiceHostAllowed(*voice_call_) || !BeginVoiceAudio() ||
      SendVoicePacket(*voice_call_, Message::accept) != 0) {
    ClearVoiceCall(true);
    return;
  }
  voice_ringing_.store(false);
}

void GuiRuntime::ClearVoiceCall(bool notify) {
  if (!voice_call_) return;
  voice_audio_.Stop();
  voice_audio_active_.store(false);
  if (notify) SendVoicePacket(*voice_call_, Message::end);
  voice_call_.reset();
  voice_phase_ = VoicePhase::idle;
  voice_muted_ = false;
  voice_confirm_unmute_ = false;
  voice_ringing_.store(false);
}

void GuiRuntime::EndVoiceCall() { ClearVoiceCall(true); }

void GuiRuntime::ToggleVoiceMute() {
  if (voice_phase_ != VoicePhase::active || voice_confirm_unmute_) return;
  if (voice_call_->host && voice_muted_) {
    voice_ringing_.store(true);
    remote_input_.WaitIdle();
    const auto now = Clock::now();
    voice_confirm_after_ = now + kConsentDelay;
    voice_confirm_deadline_ = now + kRingTimeout;
    voice_confirm_unmute_ = true;
    return;
  }
  if (!voice_audio_.SetMuted(!voice_muted_)) {
    ClearVoiceCall(true);
    return;
  }
  voice_muted_ = !voice_muted_;
}

void GuiRuntime::ApplyVoiceEvent(const VoiceEvent& event, Clock::time_point now) {
  const auto source = event.source.lock();
  if (!source || !source->IsActive()) return;
  if (event.host) {
    if (!VoiceHostAllowed(event)) return;
  } else {
    const auto session = FindRemoteSession(event.id);
    if (!VoiceViewerAllowed(session) || session->peer_events_ != source) return;
  }
  const bool matches = voice_call_ && voice_call_->id == event.id &&
      voice_call_->token == event.token && voice_call_->host == event.host &&
      voice_call_->epoch == event.epoch && voice_call_->source.lock() == source;
  if (event.message == Message::invite) {
    if (matches) return;
    if (voice_call_ || QueryScreenLock() != ScreenLockState::unlocked) {
      SendVoicePacket(event, Message::end);
      return;
    }
    // No queued remote input may execute once the local consent prompt opens.
    voice_ringing_.store(true);
    remote_input_.WaitIdle();
    voice_call_ = event;
    voice_phase_ = VoicePhase::incoming;
    voice_deadline_ = now + kRingTimeout;
    voice_confirm_after_ = Clock::now() + kConsentDelay;
    voice_lock_check_ = now + kLockInterval;
    return;
  }
  if (!matches) return;
  switch (event.message) {
    case Message::accept:
      if (voice_phase_ == VoicePhase::outgoing &&
          (QueryScreenLock() != ScreenLockState::unlocked || !BeginVoiceAudio()))
        ClearVoiceCall(true);
      break;
    case Message::end:
      ClearVoiceCall(false);
      break;
    case Message::heartbeat:
      if (voice_phase_ == VoicePhase::active) voice_deadline_ = now + kPeerTimeout;
      break;
    case Message::audio:
      if (voice_phase_ == VoicePhase::active &&
          !voice_audio_.Receive(reinterpret_cast<const uint8_t*>(event.audio.data()), event.audio.size()) &&
          !voice_audio_.error().empty()) {
        LOG_WARN("Voice playback stopped: {}", voice_audio_.error());
        ClearVoiceCall(true);
      }
      break;
    case Message::invite:
      break;
  }
}

void GuiRuntime::TickVoiceCall() {
  const auto now = Clock::now();
  if (voice_call_) {
    bool allowed = now < voice_deadline_;
    if (allowed && now >= voice_lock_check_) {
      voice_lock_check_ = now + kLockInterval;
      allowed = QueryScreenLock() == ScreenLockState::unlocked;
    }
    if (allowed && voice_call_->host) allowed = VoiceHostAllowed(*voice_call_);
    if (allowed && !voice_call_->host) {
      const auto session = FindRemoteSession(voice_call_->id);
      allowed = VoiceViewerAllowed(session) && session->peer_events_ == voice_call_->source.lock();
    }
    if (!allowed) ClearVoiceCall(true);
  }
  if (voice_confirm_unmute_ && now >= voice_confirm_deadline_) {
    voice_confirm_unmute_ = false;
    voice_ringing_.store(false);
  }
  std::deque<VoiceEvent> incoming;
  {
    std::lock_guard lock(voice_events_mutex_);
    incoming.swap(voice_events_);
  }
  for (const auto& event : incoming) ApplyVoiceEvent(event, now);
  if (voice_phase_ != VoicePhase::active) return;
  if (now >= voice_heartbeat_) {
    SendVoicePacket(*voice_call_, Message::heartbeat);
    voice_heartbeat_ = now + kHeartbeatInterval;
  }
  if (!voice_audio_.Poll([this](const uint8_t* bytes, size_t size) {
        if (!voice_muted_)
          SendVoicePacket(*voice_call_, Message::audio, {reinterpret_cast<const char*>(bytes), size});
      }))
    ClearVoiceCall(true);
}

}  // namespace crossdesk
