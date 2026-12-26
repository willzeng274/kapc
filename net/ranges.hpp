#pragma once

#include <cstdint>
#include <map>

namespace net {

// A set of offsets, kept as separate ranges.
class Ranges {
public:
  struct Range {
    std::uint64_t start{};
    std::uint64_t end{}; // Not included.
    bool operator==(const Range&) const = default;
  };

  void add(Range range);
  void remove(Range range);

  [[nodiscard]] bool empty() const { return ranges_.empty(); }
  // How many offsets are in it.
  [[nodiscard]] std::uint64_t total() const;
  [[nodiscard]] Range first() const { return {ranges_.begin()->first, ranges_.begin()->second}; }

private:
  std::map<std::uint64_t, std::uint64_t> ranges_; // start to end
};

} // namespace net
