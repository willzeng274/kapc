#pragma once

#include <net/address.hpp>
#include <net/link.hpp>

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace net {

// The ways between two computers that have a connection, and which one it takes. Any address
// is only a guess until an answer came back from it. Both sides try all of them at the same
// time, because a router only lets in what it saw going out.
class Paths {
public:
  // The one that called chooses. The other side follows it.
  Paths(const Address& first, bool chooses, Time now);

  [[nodiscard]] const Address& current() const { return current_; }
  // By whoever knows better.
  void use(const Address& address, Time now);
  // Where the other computer may be, from now on.
  void offer(const std::vector<Address>& addresses, Time now);

  // For every packet of the connection, and where it came from.
  void arrived(const Address& from, const Link::Arrival& arrival, Time now);

  // Asks what is due. Returns when to call it again.
  using Ask = std::function<void(const Address& to, std::uint64_t number)>;
  [[nodiscard]] Time update(bool isWaiting, Time now, const Ask& ask);

private:
  struct Path {
    Address address;
    bool isOffered{};
    std::map<std::uint64_t, Time> asked{}; // Without an answer yet.
    std::optional<Time> heardAt{};
    std::optional<Time> answeredAt{};
    std::chrono::microseconds roundTrip{};          // The last one.
    std::deque<std::chrono::microseconds> recent{}; // The last few.
    Time askAt{};
    Clock::duration wait{};
  };

  Path& path(const Address& address, Time now);
  // Soon and often, and then less and less.
  static void hurry(Path& path, Time now);
  [[nodiscard]] bool works(const Path& path, Time now) const;
  [[nodiscard]] static std::chrono::microseconds costOf(const Path& path);
  void choose(Time now);

  std::vector<Path> paths_;
  Address current_;
  const bool chooses_;
  // Older versions do not know these questions, so the other side has to begin.
  bool isAsking_{};
  bool isLost_{}; // Nothing comes from the current one any more.
  bool wasBusy_{};
  std::uint64_t lastNumber_{};
};

} // namespace net
