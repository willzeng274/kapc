#include "arrivals.hpp"

#include <algorithm>
#include <iterator>

namespace net {

bool Arrivals::add(const std::uint64_t number, const Time now) {
  if (number < first_ || !arrived_.insert(number).second) {
    return false;
  }
  unconfirmed_.emplace(number, now);
  // Packets this much later than others are lost to the sender long ago.
  const auto last = *arrived_.rbegin();
  if (last - first_ >= kRemembered) {
    first_ = last - kRemembered + 1;
    arrived_.erase(arrived_.begin(), arrived_.lower_bound(first_));
    unconfirmed_.erase(unconfirmed_.begin(), unconfirmed_.lower_bound(first_));
  }
  return true;
}

void Arrivals::confirmed(const Reported& report) {
  for (auto at = unconfirmed_.lower_bound(report.first);
       at != unconfirmed_.end() && at->first < report.end;) {
    at = at->second <= report.at ? unconfirmed_.erase(at) : std::next(at);
  }
}

std::optional<Arrivals::Report> Arrivals::report(const std::size_t most, const Time now) const {
  if (unconfirmed_.empty()) {
    return std::nullopt;
  }
  const auto end = unconfirmed_.rbegin()->first + 1;
  Report report;
  report.count =
      static_cast<std::size_t>(std::min<std::uint64_t>(end - unconfirmed_.begin()->first, most));
  report.first = end - report.count;
  const auto place = [&](const std::uint64_t number) -> std::uint16_t& {
    return report.arrivals[static_cast<std::size_t>(number - report.first)].ago;
  };
  std::fill_n(report.arrivals.begin(), report.count, wire::Arrival{kNotArrived});
  for (auto at = arrived_.lower_bound(report.first); at != arrived_.end() && *at < end; ++at) {
    place(*at) = kArrivedLongAgo;
  }
  for (auto at = unconfirmed_.lower_bound(report.first); at != unconfirmed_.end(); ++at) {
    const auto ago = std::chrono::duration_cast<ArrivalStep>(now - at->second).count();
    place(at->first) =
        static_cast<std::uint16_t>(std::clamp<std::int64_t>(ago, 0, kArrivedLongAgo));
  }
  return report;
}

} // namespace net
