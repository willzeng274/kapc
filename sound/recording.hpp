#pragma once

#include <sound/devices.hpp>
#include <sound/stream.hpp>

#include <SDL3/SDL.h>

#include <vector>

namespace sound {

inline constexpr SDL_AudioSpec kFormat{SDL_AUDIO_F32, kChannels, kRate};
using OwnedStream = std::unique_ptr<SDL_AudioStream, void (*)(SDL_AudioStream*)>;

class Recording {
public:
  // A device that is 0 does not exist.
  Recording(SDL_AudioDeviceID device, OnSamples onSamples);
  Recording(const Recording&) = delete;
  Recording& operator=(const Recording&) = delete;

  [[nodiscard]] bool works() const { return stream_ != nullptr; }

private:
  static void onData(void* context, SDL_AudioStream* stream, int more, int total);

  OnSamples onSamples_;
  std::vector<float> samples_;
  OwnedStream stream_{nullptr, &SDL_DestroyAudioStream}; // Last, because it uses the others.
};

} // namespace sound
