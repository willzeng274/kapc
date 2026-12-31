#include "cable.hpp"

#include "wifi.hpp"

#include <algorithm>

using namespace std::chrono_literals;

namespace {

// When a packet can leave that would otherwise leave now.
net::Time afterFreeze(const net::Time time, const NetworkOptions& options) {
  if (options.freezeEvery == 0us) {
    return time;
  }
  const auto place = (time.time_since_epoch() + options.startsAt) % options.freezeEvery;
  return place < options.freezeFor ? time + (options.freezeFor - place) : time;
}

} // namespace

void Cable::copyFile(const net::Time now, const NetworkOptions& options) {
  constexpr double kPacket = 1400; // Bytes
  if (!options.isShared) {
    nextOfFile_ = now;
    return;
  }
  for (nextOfFile_ = std::max(nextOfFile_, now - 1s); nextOfFile_ <= now;) {
    const auto at = nextOfFile_;
    const auto waits = std::max<net::Clock::duration>(freeAt_ - at, 0us);
    const auto roundTrip = 2 * options.delay + waits;
    if (waits > options.longestQueue) {
      if (at - halvedAt_ > roundTrip) {
        halvedAt_ = at;
        fileWindow_ = std::max(fileWindow_ / 2, 2.0);
      }
    } else {
      freeAt_ = std::max(freeAt_, at) +
                std::chrono::duration_cast<net::Clock::duration>(
                    std::chrono::duration<double>{kPacket / options.bytesPerSecond});
      fileWindow_ += 1 / fileWindow_;
    }
    nextOfFile_ += std::chrono::duration_cast<net::Clock::duration>(roundTrip / fileWindow_) + 1us;
  }
}

Cable::Sent Cable::send(const std::size_t size, const net::Time now, const NetworkOptions& options,
                        std::mt19937_64& random) {
  const auto chance = [&](const double probability) {
    return std::uniform_real_distribution<>{}(random) < probability;
  };
  copyFile(now, options);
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
    auto arrival = freeAt_ + options.delay + extra;
    const auto addMeasured = [&](const auto& late, const auto every, const auto part) {
      const auto place =
          static_cast<std::size_t>((freeAt_.time_since_epoch() + options.startsAt) / every);
      arrival = std::max(arrival + part * late[place % late.size()], lastArrival_);
      lastArrival_ = arrival;
    };
    if (options.likeWifi) {
      addMeasured(kWifi, kWifiEvery, 100us);
    }
    if (options.likeFar) {
      addMeasured(kFar, kFarEvery, 50us); // Half of it on each way.
    }
    sent.arrivals.push_back(arrival);
  }
  return sent;
}
