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

struct Microphone::State {
  Recording recording;
};

Microphone::Microphone(OnSamples onSamples)
    : state_{new State{.recording{SDL_AUDIO_DEVICE_DEFAULT_RECORDING, std::move(onSamples)}}} {}
Microphone::~Microphone() = default;
bool Microphone::works() const {
  return state_->recording.works();
}

struct Speaker::State {
  Fill fill;
  std::vector<float> samples;
  OwnedStream stream{nullptr, &SDL_DestroyAudioStream}; // Last, because it uses the others.

  static void onData(void* const context, SDL_AudioStream* const stream, const int needed, int) {
    auto& state = *static_cast<State*>(context);
    state.samples.resize(static_cast<std::size_t>(std::max(needed, 0) / kSampleSize));
    state.fill(state.samples);
    SDL_PutAudioStreamData(stream, state.samples.data(),
                           static_cast<int>(state.samples.size()) * kSampleSize);
  }
};

Speaker::Speaker(Fill fill) : state_{std::make_unique<State>()} {
  state_->fill = std::move(fill);
  state_->stream.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &kFormat,
                                                 &State::onData, state_.get()));
  SDL_ResumeAudioStreamDevice(state_->stream.get());
}
Speaker::~Speaker() = default;
bool Speaker::works() const {
  return state_->stream != nullptr;
}

} // namespace sound
