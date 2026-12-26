#include "arrivals.hpp"

#include <algorithm>

namespace net {

bool Arrivals::add(const std::uint64_t number, const Time now) {
  if (number < first_ || !arrived_.try_emplace(number, now).second) {
    return false;
  }
  // Packets this much later than others are lost to the sender long ago.
  const auto last = arrived_.rbegin()->first;
  if (last - first_ >= kMostInReport) {
    first_ = last - kMostInReport + 1;
    arrived_.erase(arrived_.begin(), arrived_.lower_bound(first_));
  }
  return true;
}

void Arrivals::confirmed(const std::uint64_t end) {
  if (end > first_) {
    first_ = end;
    arrived_.erase(arrived_.begin(), arrived_.lower_bound(first_));
  }
}

std::optional<Arrivals::Report> Arrivals::report(const std::size_t most, const Time now) const {
  if (arrived_.empty()) {
    return std::nullopt;
  }
  const auto end = arrived_.rbegin()->first + 1;
  Report report;
  report.count = static_cast<std::size_t>(std::min<std::uint64_t>(end - first_, most));
  report.first = end - report.count;
  std::fill_n(report.arrivals.begin(), report.count, wire::Arrival{kNotArrived});
  for (auto at = arrived_.lower_bound(report.first); at != arrived_.end(); ++at) {
    const auto ago = std::chrono::duration_cast<ArrivalStep>(now - at->second).count();
    report.arrivals[static_cast<std::size_t>(at->first - report.first)].ago =
        static_cast<std::uint16_t>(std::clamp<std::int64_t>(ago, 0, kArrivedLongAgo));
  }
  return report;
}

} // namespace net
