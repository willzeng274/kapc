#include "cable.hpp"

#include <algorithm>

using namespace std::chrono_literals;

namespace {

// When a packet can leave that would otherwise leave now.
net::Time afterFreeze(const net::Time time, const NetworkOptions& options) {
  if (options.freezeEvery == 0us) {
    return time;
  }
  const auto place = time.time_since_epoch() % options.freezeEvery;
  return place < options.freezeFor ? time + (options.freezeFor - place) : time;
}

} // namespace

Cable::Sent Cable::send(const std::size_t size, const net::Time now, const NetworkOptions& options,
                        std::mt19937_64& random) {
  const auto chance = [&](const double probability) {
    return std::uniform_real_distribution<>{}(random) < probability;
  };
  const auto start = afterFreeze(std::max(freeAt_, now), options);
  Sent sent{.waits = std::chrono::duration_cast<std::chrono::microseconds>(start - now)};
  if (chance(options.loss) || sent.waits > options.longestQueue) {
    return sent;
  }
  freeAt_ = start + std::chrono::duration_cast<net::Clock::duration>(std::chrono::duration<double>{
                        static_cast<double>(size) / options.bytesPerSecond});
  const int copies = chance(options.copies) ? 2 : 1;
  for (int copy = 0; copy < copies; ++copy) {
    const auto extra = std::chrono::microseconds{static_cast<std::int64_t>(
        random() % static_cast<std::uint64_t>(options.jitter.count() + 1))};
    sent.arrivals.push_back(freeAt_ + options.delay + extra);
  }
  return sent;
}
