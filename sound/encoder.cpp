#include <sound/stream.hpp>

#include <opus.h>

#include <algorithm>
#include <array>
#include <new>
#include <utility>

namespace sound {
namespace {

// Music sounds the same as the original from about here.
constexpr int kBitsPerSecond = 128'000;
// The most that Opus recommends to have room for.
constexpr std::size_t kMostBytes = 4000;

} // namespace

struct Encoder::State {
  std::unique_ptr<OpusEncoder, void (*)(OpusEncoder*)> opus{nullptr, &opus_encoder_destroy};
  std::vector<float> samples;
  std::uint32_t number{};
  Bytes last;
  bool isSilent{true};
};

Encoder::Encoder() : state_{std::make_unique<State>()} {
  int error = 0;
  state_->opus.reset(
      opus_encoder_create(kRate, kChannels, OPUS_APPLICATION_RESTRICTED_LOWDELAY, &error));
  if (!state_->opus) {
    throw std::bad_alloc{};
  }
  opus_encoder_ctl(state_->opus.get(), OPUS_SET_BITRATE(kBitsPerSecond));
}
Encoder::~Encoder() = default;

void Encoder::give(const std::span<const float> samples) {
  state_->samples.insert(state_->samples.end(), samples.begin(), samples.end());
}

std::optional<Packet> Encoder::take() {
  auto& state = *state_;
  while (state.samples.size() >= kSamplesInPacket) {
    const auto end = state.samples.begin() + kSamplesInPacket;
    const bool isSilent =
        std::all_of(state.samples.begin(), end, [](const float sample) { return sample == 0; });
    std::array<unsigned char, kMostBytes> out;
    const auto size =
        opus_encode_float(state.opus.get(), state.samples.data(),
                          static_cast<int>(kSamplesInPacket) / kChannels, out.data(), kMostBytes);
    state.samples.erase(state.samples.begin(), end);
    ++state.number;
    // Nothing is sent while there is nothing to hear, except the end of it.
    if (size <= 0 || (std::exchange(state.isSilent, isSilent) && isSilent)) {
      state.last.clear();
      continue;
    }
    const auto* const start = reinterpret_cast<const std::byte*>(out.data());
    Packet packet{.number = state.number, .sound = {start, start + size}, .before = {}};
    packet.before = std::exchange(state.last, packet.sound);
    return packet;
  }
  return std::nullopt;
}

} // namespace sound
