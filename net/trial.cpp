#include "trial.hpp"

#include <algorithm>

namespace net {
namespace {

using namespace std::chrono_literals;

constexpr double perSecond(const double megabits) {
  return megabits * 1e6 / 8;
}

// From here on enough packets are sent to see how the network is.
constexpr double kEnough = perSecond(5);
// How much faster, and with how many packets. Two could be together by chance.
constexpr double kFaster = 4;
constexpr std::size_t kPackets = 8;
constexpr std::size_t kMayBeLost = 1; // Poor Wi-Fi loses one of so many at any speed.
// They hardly ever arrive exactly as they were sent.
constexpr double kCarried = 0.6;
constexpr double kOfWhatArrived = 0.85;

// Half and twice as long are about as good.
constexpr Clock::duration kFirstWait = 1s;
// So few packets in this time are less than 3 kbit/s, which nobody notices.
constexpr Clock::duration kLongestWait = 30s;
// Everything that still arrives did so by then.
constexpr auto kGiveUp = 2s;

} // namespace

bool Trial::isDue(const double bytesPerSecond, const bool wantsMore, const Time now) {
  if (sent_ == kPackets && now >= nextAt_) { // Nobody said what became of them.
    begin(std::min(wait_ * 2, kLongestWait), now);
  }
  if (sent_ > 0) {
    return sent_ < kPackets && now >= nextAt_;
  }
  if (bytesPerSecond >= kEnough) {
    wait_ = {};
    return false;
  }
  if (wait_ == Clock::duration{}) {
    begin(kFirstWait, now);
  }
  if (!wantsMore) {
    return false;
  }
  rate_ = std::min(bytesPerSecond * kFaster, kEnough);
  return now >= nextAt_;
}

void Trial::sent(const std::size_t size, const Time now) {
  if (sent_ == 0) {
    firstSent_ = now;
  } else {
    bytes_ += size;
  }
  lastSent_ = now;
  ++sent_;
  nextAt_ = now + (sent_ == kPackets
                       ? Clock::duration{kGiveUp}
                       : std::chrono::duration_cast<Clock::duration>(
                             std::chrono::duration<double>{static_cast<double>(size) / rate_}));
}

std::optional<double> Trial::arrived(const TheirTime at, const Time now) {
  if (sent_ == 0) {
    return std::nullopt; // It was given up.
  }
  firstArrived_ = std::min(firstArrived_.value_or(at), at);
  lastArrived_ = arrived_ == 0 ? at : std::max(lastArrived_, at);
  ++arrived_;
  return judge(now);
}

std::optional<double> Trial::lost(const Time now) {
  if (sent_ == 0) {
    return std::nullopt;
  }
  ++lost_;
  return judge(now);
}

std::optional<double> Trial::judge(const Time now) {
  if (arrived_ + lost_ < kPackets) {
    return std::nullopt;
  }
  const std::chrono::duration<double> took = std::max<Clock::duration>(
      lastSent_ - firstSent_, lastArrived_ - firstArrived_.value_or(lastArrived_));
  const double carries = static_cast<double>(bytes_) / took.count();
  if (lost_ > kMayBeLost || carries < rate_ * kCarried) {
    begin(std::min(wait_ * 2, kLongestWait), now);
    return std::nullopt;
  }
  begin(kFirstWait, now);
  return carries * kOfWhatArrived;
}

void Trial::begin(const Clock::duration wait, const Time now) {
  *this = Trial{};
  wait_ = wait;
  nextAt_ = now + wait;
}

} // namespace net
