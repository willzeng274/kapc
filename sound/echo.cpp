#include <sound/call.hpp>

#include <api/audio/audio_processing.h>

#include <algorithm>
#include <array>

namespace sound {
namespace {

constexpr std::size_t kFrames = kSamplesInPacket / kChannels;

using Mono = std::array<float, kFrames>;

void toMono(const std::span<const float> samples, Mono& mono) {
  for (std::size_t frame = 0; frame < kFrames; ++frame) {
    mono.at(frame) = (samples[frame * kChannels] + samples[frame * kChannels + 1]) / 2;
  }
}

webrtc::AudioProcessing::Config wanted() {
  webrtc::AudioProcessing::Config config;
  config.echo_canceller.enabled = true;
  config.high_pass_filter.enabled = true;
  config.noise_suppression.enabled = true;
  config.gain_controller2.enabled = true; // Everyone is about as loud.
  config.gain_controller2.adaptive_digital.enabled = true;
  return config;
}

} // namespace

struct EchoFilter::State {
  rtc::scoped_refptr<webrtc::AudioProcessing> filter{
      webrtc::AudioProcessingBuilder{}.SetConfig(wanted()).Create()};
  webrtc::StreamConfig format{kRate, 1};
  Mono mono{};
};

EchoFilter::EchoFilter() : state_{std::make_unique<State>()} {}
EchoFilter::~EchoFilter() = default;

void EchoFilter::played(const std::span<const float> samples) {
  auto& [filter, format, mono] = *state_;
  toMono(samples, mono);
  float* const channel = mono.data();
  filter->ProcessReverseStream(&channel, format, format, &channel);
}

void EchoFilter::clean(const std::span<float> samples) {
  auto& [filter, format, mono] = *state_;
  toMono(samples, mono);
  float* const channel = mono.data();
  filter->set_stream_delay_ms(0); // It finds out by itself how late the echo is.
  filter->ProcessStream(&channel, format, format, &channel);
  for (std::size_t frame = 0; frame < kFrames; ++frame) {
    std::ranges::fill(samples.subspan(frame * kChannels, kChannels), mono.at(frame));
  }
}

} // namespace sound
