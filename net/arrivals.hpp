#pragma once

#include <net/link.hpp>

#include <wire.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>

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
  // About as many as one packet has room for.
  static constexpr std::size_t kMostInReport = 512;
  // Packets can overtake each other. At 200 Mbps so many arrive in a fifth of a second.
  static constexpr std::size_t kRemembered = 4096;

  // False for a copy, or a packet so old that it cannot be told from one.
  [[nodiscard]] bool add(std::uint64_t number, Time now);

  // Which packets a report was about, and when it was written.
  struct Reported {
    std::uint64_t first{};
    std::uint64_t end{};
    Time at;
  };
  // The other side has seen it. What arrived later, although it was sent before, is not in it.
  void confirmed(const Reported& report);

  struct Report {
    std::uint64_t first{};
    std::size_t count{};
    std::array<wire::Arrival, kMostInReport> arrivals;
    [[nodiscard]] std::uint64_t end() const { return first + count; }
  };
  [[nodiscard]] std::optional<Report> report(std::size_t most, Time now) const;

private:
  std::uint64_t first_{}; // Everything before this is too old.
  std::set<std::uint64_t> arrived_;
  std::map<std::uint64_t, Time> unconfirmed_; // Those that the other side may not know of.
};

} // namespace net
