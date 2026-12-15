#include "features/devices/voice_audio.h"

#include <SDL3/SDL.h>

#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

#if defined(__linux__) && !defined(__OHOS__)
#include "platform/linux/speaker_capturer/speaker_capturer_linux.h"
#endif

namespace {
bool capture_started = false;
bool capture_fails = false;

void Require(bool condition, const char* message) {
  if (condition) return;
  std::cerr << message << '\n';
  std::exit(EXIT_FAILURE);
}
}  // namespace

// Link this test in place of microphone_capture.cpp. SDL's dummy backend
// provides playback, while this fake supplies one 10 ms capture frame per poll.
namespace crossdesk {
MicrophoneCapture::MicrophoneCapture() = default;
MicrophoneCapture::~MicrophoneCapture() = default;

bool MicrophoneCapture::Start() {
  capture_started = !capture_fails;
  return capture_started;
}

bool MicrophoneCapture::Drain(
    const std::function<void(const char*, size_t)>& send) {
  if (!capture_started) return false;
  std::array<int16_t, 480> samples{};
  for (size_t i = 0; i < samples.size(); ++i)
    samples[i] = static_cast<int16_t>((i % 48) * 100 - 2400);
  send(reinterpret_cast<const char*>(samples.data()), sizeof(samples));
  return true;
}

void MicrophoneCapture::Stop() { capture_started = false; }
}  // namespace crossdesk

int main() {
  using crossdesk::VoiceAudio;
  Require(SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"), "Could not select SDL dummy audio");
  Require(SDL_Init(SDL_INIT_AUDIO), "Could not initialize SDL dummy audio");

  VoiceAudio call;
  capture_fails = true;
  Require(!call.Start(), "Start reported success when the microphone failed");
  capture_fails = false;
  Require(call.Start(), "Could not start voice");
  std::vector<uint8_t> packet;
  auto copy_packet = [&](const uint8_t* bytes, size_t size) {
    packet.assign(bytes, bytes + size);
  };
  Require(call.Poll(copy_packet) && !packet.empty(), "No encoded packet from capture");
  Require(!call.Receive(nullptr, packet.size()), "Accepted null data");
  Require(!call.Receive(packet.data(), packet.size() + 256), "Accepted oversized data");
  const uint8_t wrong_duration[] = {0x03, 0x00};
  Require(!call.Receive(wrong_duration, sizeof(wrong_duration)), "Accepted invalid Opus frame");
  for (int i = 0; i < 100; ++i)
    Require(call.Receive(packet.data(), packet.size()), "Playback failed under a packet burst");
  Require(call.SetMuted(true) && !capture_started, "Mute did not stop capture");
  Require(call.Receive(packet.data(), packet.size()), "Mute stopped incoming audio");
  packet.clear();
  Require(call.Poll(copy_packet) && packet.empty(), "Mute sent audio");
  Require(call.SetMuted(false) && capture_started, "Unmute did not restart capture");
  Require(call.Poll(copy_packet) && !packet.empty(), "Unmute did not send audio");
  call.Stop();
  Require(!capture_started && !call.Receive(packet.data(), packet.size()),
          "Stop did not close capture and playback");
  Require(call.Start() && call.Poll(copy_packet), "Start after stop failed");
  call.Stop();
  SDL_Quit();
}
