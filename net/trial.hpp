#pragma once

#include <net/link.hpp>

#include <chrono>
#include <cstddef>
#include <optional>

namespace net {

// Finds out whether a slow connection could be faster, by sending a few packets faster than usual.
//
// Whoever sends little learns little. On Wi-Fi each packet takes a different time, and the few of a
// slow connection cannot be told from ones that wait in a queue. But when packets arrive as closely
// after each other as they were sent, the network carries at least that. WebRTC does the same.
//
// It costs a slow network some time each time, so it waits longer after each trial that failed.
class Trial {
public:
  // On the clock of the computer that received it. Only differences matter.
  using TheirTime = std::chrono::microseconds;

  // Whether a packet should go out now, for a connection that sends that much at the moment and
  // would like to send more.
  [[nodiscard]] bool isDue(double bytesPerSecond, bool wantsMore, Time now);
  // When the next packet of one that began should go out.
  [[nodiscard]] Time nextAt() const { return sent_ > 0 ? nextAt_ : Time::max(); }
  void sent(std::size_t size, Time now);

  // What became of one. Returns how much the network carries, if it is more than what is sent.
  [[nodiscard]] std::optional<double> arrived(TheirTime at, Time now);
  [[nodiscard]] std::optional<double> lost(Time now);
  // The connection takes another way.
  void reset() { *this = Trial{}; }

private:
  [[nodiscard]] std::optional<double> judge(Time now);
  void begin(Clock::duration wait, Time now);

  Time nextAt_{};
  Clock::duration wait_{};
  double rate_{}; // Of the one that is going on.
  std::size_t sent_{};
  std::size_t arrived_{};
  std::size_t lost_{};
  std::size_t bytes_{}; // Without the first, because the time begins with it.
  Time firstSent_{};
  Time lastSent_{};
  std::optional<TheirTime> firstArrived_{};
  TheirTime lastArrived_{};
};

} // namespace net
