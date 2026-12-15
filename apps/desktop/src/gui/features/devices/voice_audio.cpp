#include "voice_audio.h"

#ifndef __OHOS__
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_error.h>
#include <opus/opus.h>

#include <array>
#include <cstring>
#endif

namespace crossdesk {
#ifndef __OHOS__
namespace {

constexpr int kSampleRate = 48000;
constexpr int kFrameSamples = kSampleRate / 100;
constexpr int kFrameBytes = kFrameSamples * sizeof(int16_t);
constexpr int kPlaybackLimitBytes = 16 * kFrameBytes;
// Single 10 ms Opus packet. The encoder targets 24 kbit/s.
constexpr int kPacketLimit = 256;

}  // namespace
#endif

VoiceAudio::~VoiceAudio() { Stop(); }

bool VoiceAudio::SupportsPlatform() {
#if defined(_WIN32) || defined(__APPLE__) || (defined(__linux__) && !defined(__OHOS__))
  return true;
#else
  return false;
#endif
}

bool VoiceAudio::Start() {
#ifdef __OHOS__
  error_ = "Voice calls are unavailable on this platform.";
  return false;
#else
  if (playback_) return true;
  error_.clear();
  int result = OPUS_OK;
  encoder_ = opus_encoder_create(kSampleRate, 1, OPUS_APPLICATION_VOIP, &result);
  if (encoder_) result = opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(24000));
  if (result == OPUS_OK)
    decoder_ = opus_decoder_create(kSampleRate, 1, &result);
  if (result != OPUS_OK || !encoder_ || !decoder_) {
    error_ = "Cannot initialize the voice codec.";
    Stop();
    return false;
  }

  SDL_AudioSpec format{};
  format.freq = kSampleRate;
  format.channels = 1;
  format.format = SDL_AUDIO_S16;
  playback_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                        &format, nullptr, nullptr);
  if (!playback_ || !SDL_ResumeAudioStreamDevice(playback_)) {
    error_ = SDL_GetError();
    Stop();
    return false;
  }
  if (!capture_.Start()) {
    error_ = capture_.error();
    Stop();
    return false;
  }
  return true;
#endif
}

void VoiceAudio::Stop() {
  capture_.Stop();
#ifndef __OHOS__
  if (playback_) SDL_DestroyAudioStream(playback_);
  if (encoder_) opus_encoder_destroy(encoder_);
  if (decoder_) opus_decoder_destroy(decoder_);
#endif
  playback_ = nullptr;
  encoder_ = nullptr;
  decoder_ = nullptr;
  muted_ = false;
}

bool VoiceAudio::SetMuted(bool muted) {
#ifdef __OHOS__
  return false;
#else
  if (!playback_) return false;
  if (muted == muted_) return true;
  if (muted) {
    capture_.Stop();
    opus_encoder_ctl(encoder_, OPUS_RESET_STATE);
  } else if (!capture_.Start()) {
    error_ = capture_.error();
    return false;
  }
  muted_ = muted;
  error_.clear();
  return true;
#endif
}

bool VoiceAudio::Poll(const std::function<void(const uint8_t*, size_t)>& send) {
#ifdef __OHOS__
  return false;
#else
  if (!playback_) return false;
  if (muted_) return true;
  bool encoded = true;
  const bool captured = capture_.Drain([&](const char* bytes, size_t size) {
    if (!encoded || size != kFrameBytes) return;
    std::array<int16_t, kFrameSamples> pcm;
    std::memcpy(pcm.data(), bytes, sizeof(pcm));
    std::array<uint8_t, kPacketLimit> packet;
    const int count = opus_encode(encoder_, pcm.data(), pcm.size(),
                                  packet.data(), packet.size());
    if (count > 0) send(packet.data(), count);
    else encoded = false;
  });
  if (!captured) error_ = capture_.error();
  else if (!encoded) error_ = "Cannot encode voice audio.";
  return captured && encoded;
#endif
}

bool VoiceAudio::Receive(const uint8_t* packet, size_t size) {
#ifdef __OHOS__
  return false;
#else
  if (!playback_ || !packet || size == 0 || size > kPacketLimit ||
      opus_packet_get_nb_samples(packet, size, kSampleRate) != kFrameSamples)
    return false;

  std::array<int16_t, kFrameSamples> pcm;
  if (opus_decode(decoder_, packet, size, pcm.data(), pcm.size(), 0) != kFrameSamples)
    return false;

  const int queued = SDL_GetAudioStreamQueued(playback_);
  if (queued >= 0 &&
      (queued <= kPlaybackLimitBytes - kFrameBytes || SDL_ClearAudioStream(playback_)) &&
      SDL_PutAudioStreamData(playback_, pcm.data(), kFrameBytes))
    return true;
  error_ = SDL_GetError();
  return false;
#endif
}

}  // namespace crossdesk
