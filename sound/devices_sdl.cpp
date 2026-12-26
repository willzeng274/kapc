#include "later.hpp"
#include "recording.hpp"

#include <algorithm>

namespace sound {
namespace {

constexpr int kSampleSize = sizeof(float);

} // namespace

Recording::Recording(const SDL_AudioDeviceID device, OnSamples onSamples)
    : onSamples_{std::move(onSamples)} {
  if (device != 0) {
    stream_.reset(SDL_OpenAudioDeviceStream(device, &kFormat, &onData, this));
    SDL_ResumeAudioStreamDevice(stream_.get());
  }
}

void Recording::onData(void* const context, SDL_AudioStream* const stream, int, int) {
  auto& recording = *static_cast<Recording*>(context);
  auto& samples = recording.samples_;
  samples.resize(
      static_cast<std::size_t>(std::max(SDL_GetAudioStreamAvailable(stream), 0) / kSampleSize));
  const int size = SDL_GetAudioStreamData(stream, samples.data(),
                                          static_cast<int>(samples.size()) * kSampleSize);
  if (size > 0) {
    recording.onSamples_(std::span{samples}.first(static_cast<std::size_t>(size / kSampleSize)));
  }
}

Device recordMicrophone(OnSamples onSamples) {
  return later<std::span<const float>>(std::move(onSamples), [](OnSamples use) {
    return std::make_shared<Recording>(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, std::move(use));
  });
}

namespace {

struct Speaker {
  Fill fill;
  std::vector<float> samples;
  OwnedStream stream{nullptr, &SDL_DestroyAudioStream}; // Last, because it uses the others.

  explicit Speaker(Fill use) : fill{std::move(use)} {
    stream.reset(
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &kFormat, &onData, this));
    SDL_ResumeAudioStreamDevice(stream.get());
  }

  static void onData(void* const context, SDL_AudioStream* const stream, const int needed, int) {
    auto& speaker = *static_cast<Speaker*>(context);
    // Silence, if nobody fills it any more.
    speaker.samples.assign(static_cast<std::size_t>(std::max(needed, 0) / kSampleSize), 0);
    speaker.fill(speaker.samples);
    SDL_PutAudioStreamData(stream, speaker.samples.data(),
                           static_cast<int>(speaker.samples.size()) * kSampleSize);
  }
};

} // namespace

Device play(Fill fill) {
  return later<std::span<float>>(
      std::move(fill), [](Fill use) { return std::make_shared<Speaker>(std::move(use)); });
}

} // namespace sound
