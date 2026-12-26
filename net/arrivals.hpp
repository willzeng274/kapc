#pragma once

#include <net/link.hpp>

#include <wire.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>

namespace net {

// How a report says when a packet arrived: how long ago, in steps short enough
// to see a queue building up. A list of these covers the last quarter second,
// which is far longer than a report is held back.
using ArrivalStep = std::chrono::duration<std::int64_t, std::ratio<4, 1'000'000>>;
inline constexpr std::uint16_t kNotArrived = 0xFFFF;
inline constexpr std::uint16_t kArrivedLongAgo = 0xFFFE;

// Remembers which packets arrived, to refuse copies and to write reports.
class Arrivals {
public:
  static constexpr std::size_t kMostInReport = 512;

  // False for a copy, or a packet so old that it cannot be told from one.
  [[nodiscard]] bool add(std::uint64_t number, Time now);
  // The other side has seen a report that ended here.
  void confirmed(std::uint64_t end);

  struct Report {
    std::uint64_t first{};
    std::size_t count{};
    std::array<wire::Arrival, kMostInReport> arrivals;
    [[nodiscard]] std::uint64_t end() const { return first + count; }
  };
  [[nodiscard]] std::optional<Report> report(std::size_t most, Time now) const;

private:
  std::uint64_t first_{}; // Everything before this is settled.
  std::map<std::uint64_t, Time> arrived_;
};

} // namespace net
