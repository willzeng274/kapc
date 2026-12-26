#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace sound {

// Everything is 48 kHz stereo, left and right in turn, from -1 to 1.
inline constexpr int kRate = 48'000;
inline constexpr int kChannels = 2;
// A packet has 10 ms. Shorter ones cost more, and longer ones arrive later.
inline constexpr std::size_t kSamplesInPacket = std::size_t{kRate} / 100 * kChannels;

using Bytes = std::vector<std::byte>;

struct Packet {
  std::uint32_t number{};
  Bytes sound;
  // The one before it once more, so that a single lost packet cannot be heard.
  Bytes before;
};

class Encoder {
public:
  Encoder();
  ~Encoder();

  // Takes any number of samples. Call take until there is nothing left.
  void give(std::span<const float> samples);
  [[nodiscard]] std::optional<Packet> take();

private:
  struct State;
  std::unique_ptr<State> state_;
};

// Puts packets in order and turns them into sound again. Waits as short as the
// network allows before it plays one, and fills in for those that are missing.
class Player {
public:
  Player();
  ~Player();

  // These two may be called from different threads.
  void give(const Packet& packet);
  // Always fills all of it. With silence if there is nothing to play.
  void play(std::span<float> samples);

  // How long sound waits here.
  [[nodiscard]] std::size_t packetsWaiting() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace sound
