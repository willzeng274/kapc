#pragma once

#include <net/link.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>

namespace net {

// Decides how fast to send. It looks for the most the network carries without
// packets waiting in a queue somewhere, because a queue delays everything,
// including the mouse.
//
// Waiting shows up as packets that take longer than the fastest recent one. That
// is the idea behind LEDBAT (RFC 6817) and Google Congestion Control. As in the
// latter, too much waiting sets the rate to a bit less than what arrived.
//
// Someone who copies a file on the same network keeps its queue full, however little is
// sent here. Whoever only looks at the waiting then gives up everything. So a queue that
// does not get shorter for half of the rate counts as the one of someone else, and until it
// is gone only lost packets say what is too much. Copa (NSDI 2018) does the same.
class Rate {
public:
  // On the clock of the computer that received it. Only differences matter.
  using TheirTime = std::chrono::microseconds;

  explicit Rate(Time now);

  void sent(std::size_t size, Time now);
  void arrived(std::size_t size, Time sent, TheirTime arrived, Time now);
  void lost();
  // One of those only took long.
  void notLost();
  // There was something to send, but too much is on its way already.
  void heldBack(Time now) { heldBackAt_ = now; }
  // Call after a group of the above.
  void update(std::chrono::microseconds roundTrip, Time now);

  // The network carried this much for a moment, so what looked like a queue was not ours.
  void proven(double bytesPerSecond, Time now);
  // Whether enough of the rate is used to say something about it.
  [[nodiscard]] bool isUsed(Time now) const;

  [[nodiscard]] double bytesPerSecond() const { return rate_; }
  // How much faster than that a video frame may go out.
  [[nodiscard]] double burst() const { return burst_; }
  // How long packets are waiting in a queue at the moment.
  [[nodiscard]] std::chrono::microseconds waiting() const { return waiting_; }
  // The most that may be on its way.
  [[nodiscard]] double mostOnTheWay() const;

private:
  struct Arrival {
    Time seen;
    Time sent;
    TheirTime arrived{};
    std::size_t size{};
  };
  struct Sent {
    Time at;
    std::size_t size{};
  };

  void forgetOld(Time now);
  [[nodiscard]] std::chrono::microseconds shortestTrip(Time since) const;
  [[nodiscard]] std::chrono::microseconds usualTrip() const;
  [[nodiscard]] double arrivingPerSecond() const;
  [[nodiscard]] double sendingPerSecond() const;
  [[nodiscard]] double carried() const; // The most of the last seconds.
  [[nodiscard]] static double sizeOf(const std::deque<Sent>& all);
  // More arrives than was sent, so a queue is on its way out.
  [[nodiscard]] bool isDraining() const;
  // About as much arrives as is sent.
  [[nodiscard]] bool keepsUp() const;
  void slowTo(double rate, Time now);
  // Whether the queue is someone else's.
  void lookAtQueue(std::chrono::microseconds standing, Time now);
  void tryLess(std::chrono::microseconds roundTrip, Time now);

  double rate_;
  double burst_;
  double usualLoss_{};
  double limit_{}; // What arrived the last time it was too much. 0 if never.
  Time changedAt_;
  Time slowedAt_;
  Time heldBackAt_{};
  Time lastArrivalAt_{};
  Time resumedAt_{}; // After a pause.
  std::chrono::microseconds waiting_{};

  std::optional<double> rateAtQueue_{}; // When the queue that is there now began.
  std::optional<Time> notDrainingSince_{};
  std::optional<Time> littleSince_{}; // There is a queue, and little was sent.
  std::optional<Time> emptySince_{};
  bool isShared_{};
  bool beganWithLittle_{}; // So it is surely someone else's.
  double carried_{};       // The most bytes a second, over this and the previous period.
  double carriedBefore_{};
  Time carriedSince_{};
  double lately_{}; // The same, over a longer time.
  double latelyBefore_{};
  Time latelySince_;
  // From time to time less is sent, to see whether the queue is only ours by now.
  Time tryAt_{};
  std::optional<double> rateBefore_{}; // While that is tried.

  std::deque<Arrival> arrivals_;
  std::deque<Sent> sent_;
  std::deque<Sent> received_; // The same, by when it was seen to arrive.
  std::size_t arrivedCount_{};
  std::size_t lostCount_{};
  Time lossesSince_{};

  // The shortest trip, over this and the previous period.
  std::chrono::microseconds shortest_{std::chrono::microseconds::max()};
  std::chrono::microseconds shortestBefore_{std::chrono::microseconds::max()};
  // How long most of them take without a queue, over the same.
  std::chrono::microseconds usual_{std::chrono::microseconds::max()};
  std::chrono::microseconds usualBefore_{std::chrono::microseconds::max()};
  std::chrono::microseconds roundTrip_{};
  std::chrono::microseconds shortestRoundTrip_{std::chrono::microseconds::max()};
  Time periodStart_;
};

} // namespace net
