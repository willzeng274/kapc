#include <sound/stream.hpp>

#include <opus.h>

#include <algorithm>
#include <map>
#include <new>

namespace sound {
namespace {

// How many packets wait, so that one that takes longer is still in time. Goes up
// when one was late, and down again after some time without that.
constexpr std::size_t kLeast = 2;
constexpr std::size_t kMost = 20; // 0.2 s. With more people talk over each other.
constexpr int kDownAfter = 1000;  // 10 seconds.
// When more than that were waiting for this long, the clock of the other computer
// is faster, or the network paused.
constexpr int kTooManyFor = 50;
// Opus makes something up for a missing packet. After some it is better to wait.
constexpr int kMostMadeUp = 5;

} // namespace

struct Player::State {
  mutable std::mutex mutex;
  std::unique_ptr<OpusDecoder, void (*)(OpusDecoder*)> opus{nullptr, &opus_decoder_destroy};
  std::map<std::uint32_t, Bytes> waiting;
  std::uint32_t next{};
  bool playing{};
  std::size_t wanted{kLeast};
  int inTime{};
  int tooMany{};
  int madeUp{};
  std::vector<float> samples; // Decoded, not played yet.

  void decode(const Bytes* const packet) {
    samples.assign(kSamplesInPacket, 0);
    const auto* const data =
        packet == nullptr ? nullptr : reinterpret_cast<const unsigned char*>(packet->data());
    const auto size = packet == nullptr ? 0 : static_cast<opus_int32>(packet->size());
    if (opus_decode_float(opus.get(), data, size, samples.data(),
                          static_cast<int>(kSamplesInPacket) / kChannels, 0) < 0) {
      std::ranges::fill(samples, 0.0F);
    }
  }

  void skipIfTooMany() {
    tooMany = waiting.size() > wanted ? tooMany + 1 : 0;
    if (tooMany >= kTooManyFor) {
      tooMany = 0;
      while (waiting.size() > wanted) {
        waiting.erase(waiting.begin());
      }
      next = waiting.begin()->first;
    }
  }

  void prepare() {
    if (!playing) {
      if (waiting.size() < wanted) {
        samples.assign(kSamplesInPacket, 0);
        return;
      }
      playing = true;
      next = waiting.begin()->first;
    }
    skipIfTooMany();
    const auto packet = waiting.find(next++);
    if (packet != waiting.end()) {
      decode(&packet->second);
      waiting.erase(packet);
      madeUp = 0;
      if (++inTime >= kDownAfter) {
        inTime = 0;
        wanted = std::max(wanted - 1, kLeast);
      }
      return;
    }
    decode(nullptr);
    if (++madeUp >= kMostMadeUp) {
      playing = false; // It is silent there, or the network paused.
      madeUp = 0;
    }
  }
};

Player::Player() : state_{std::make_unique<State>()} {
  int error = 0;
  state_->opus.reset(opus_decoder_create(kRate, kChannels, &error));
  if (!state_->opus) {
    throw std::bad_alloc{};
  }
}
Player::~Player() = default;

void Player::give(const Packet& packet) {
  auto& state = *state_;
  const std::scoped_lock lock{state.mutex};
  const auto add = [&](const std::uint32_t number, const Bytes& sound) {
    if (state.playing && static_cast<std::int32_t>(number - state.next) < 0) {
      return false;
    }
    if (!sound.empty() && state.waiting.size() < kMost * 2) {
      state.waiting.try_emplace(number, sound);
    }
    return true;
  };
  add(packet.number - 1, packet.before);
  if (!add(packet.number, packet.sound)) {
    state.wanted = std::min(state.wanted + 1, kMost);
    state.inTime = 0;
  }
}

void Player::play(std::span<float> samples) {
  auto& state = *state_;
  const std::scoped_lock lock{state.mutex};
  while (!samples.empty()) {
    if (state.samples.empty()) {
      state.prepare();
    }
    const auto size = std::min(samples.size(), state.samples.size());
    std::copy_n(state.samples.begin(), size, samples.begin());
    state.samples.erase(state.samples.begin(),
                        state.samples.begin() + static_cast<std::ptrdiff_t>(size));
    samples = samples.subspan(size);
  }
}

std::size_t Player::packetsWaiting() const {
  const std::scoped_lock lock{state_->mutex};
  return state_->waiting.size();
}

} // namespace sound
