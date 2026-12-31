#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>

namespace sound {

// What is written here can be read shortly after. Everything is counted in frames,
// which have a sample for each side.
class Loop {
public:
  static constexpr std::size_t kChannels = 2; // Left and right.
  // Both sides run on the same clock, but not at the same moment. 10 ms.
  static constexpr std::int64_t kDelay = 480;
  // With more than that something went wrong. 100 ms.
  static constexpr std::int64_t kMost = 4800;

  void write(const std::span<const float> samples) {
    const std::scoped_lock lock{mutex_};
    for (const float sample : samples) {
      samples_[written_++ % samples_.size()] = sample;
    }
  }

  // time only goes on, and is the same for all programs that read. Silence while
  // there is nothing new.
  void read(const std::int64_t time, const std::span<float> samples) {
    const std::scoped_lock lock{mutex_};
    const auto frames = static_cast<std::int64_t>(samples.size() / kChannels);
    const auto end = static_cast<std::int64_t>(written_ / kChannels);
    const auto left = end - (time + offset_ + frames);
    if (!follows_ || left < 0 || left > kMost) {
      // Never go back to what was read already.
      const auto start = std::max(end - kDelay - frames, std::int64_t{0});
      follows_ = start >= read_ && end >= kDelay + frames;
      offset_ = start - time;
    }
    if (!follows_) {
      std::ranges::fill(samples, 0.0F);
      return;
    }
    const auto start = static_cast<std::size_t>(time + offset_) * kChannels;
    for (std::size_t at = 0; at < samples.size(); ++at) {
      samples[at] = samples_[(start + at) % samples_.size()];
    }
    read_ = std::max(read_, time + offset_ + frames);
  }

private:
  std::mutex mutex_; // Nobody holds it for longer than a copy takes.
  std::array<float, std::size_t{4} * kMost * kChannels> samples_{};
  std::size_t written_{}; // Samples.
  std::int64_t read_{};
  std::int64_t offset_{}; // From time to a place in what was written.
  bool follows_{};
};

} // namespace sound
