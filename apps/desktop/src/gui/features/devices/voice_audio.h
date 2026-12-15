#ifndef CROSSDESK_GUI_VOICE_AUDIO_H
#define CROSSDESK_GUI_VOICE_AUDIO_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "microphone_capture.h"

struct OpusDecoder;
struct OpusEncoder;
struct SDL_AudioStream;

namespace crossdesk {

// All methods run on the UI thread. The send callback consumes packet storage
// synchronously and must not change the engine state.
class VoiceAudio {
 public:
  VoiceAudio() = default;
  ~VoiceAudio();
  VoiceAudio(const VoiceAudio&) = delete;
  VoiceAudio& operator=(const VoiceAudio&) = delete;

  static bool SupportsPlatform();
  bool Start();
  void Stop();
  bool SetMuted(bool muted);
  bool Poll(const std::function<void(const uint8_t*, size_t)>& send);
  bool Receive(const uint8_t* packet, size_t size);
  const std::string& error() const { return error_; }

 private:
  MicrophoneCapture capture_;
  SDL_AudioStream* playback_ = nullptr;
  OpusEncoder* encoder_ = nullptr;
  OpusDecoder* decoder_ = nullptr;
  bool muted_ = false;
  std::string error_;
};

}  // namespace crossdesk

#endif
