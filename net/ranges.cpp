#include "ranges.hpp"

#include <algorithm>
#include <iterator>

namespace net {

void Ranges::add(Range range) {
  if (range.start >= range.end) {
    return;
  }
  auto next = ranges_.upper_bound(range.start);
  if (next != ranges_.begin()) {
    const auto before = std::prev(next);
    if (before->second >= range.start) {
      range.start = before->first;
      range.end = std::max(range.end, before->second);
      next = ranges_.erase(before);
    }
  }
  while (next != ranges_.end() && next->first <= range.end) {
    range.end = std::max(range.end, next->second);
    next = ranges_.erase(next);
  }
  ranges_.emplace(range.start, range.end);
}

void Ranges::remove(const Range range) {
  auto at = ranges_.upper_bound(range.start);
  if (at != ranges_.begin()) {
    --at;
  }
  while (at != ranges_.end() && at->first < range.end) {
    const Range found{at->first, at->second};
    if (found.end <= range.start) {
      ++at;
      continue;
    }
    at = ranges_.erase(at);
    if (found.start < range.start) {
      ranges_.emplace(found.start, range.start);
    }
    if (found.end > range.end) {
      ranges_.emplace(range.end, found.end);
    }
  }
}

std::uint64_t Ranges::total() const {
  std::uint64_t total = 0;
  for (const auto& [start, end] : ranges_) {
    total += end - start;
  }
  return total;
}

} // namespace net
