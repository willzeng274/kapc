#pragma once

#include <net/wire.hpp>

#include <chrono>
#include <optional>

namespace net {

// Whether a socket will never send again. When there is too much at once, a system says that there
// is no room, and there is some again a moment later. A filter of macOS that got stuck, such as
// that of a VPN, says so for good, while what others send still arrives.
class Stuck {
public:
  void sent() { since_.reset(); }
  void hadNoRoom(const Time now) { since_ = since_.value_or(now); }
  [[nodiscard]] bool is(const Time now) const {
    // One that is only full has room again after some milliseconds.
    constexpr std::chrono::seconds kLongerThanAnyBurst{2};
    return since_ && now - *since_ >= kLongerThanAnyBurst;
  }

private:
  std::optional<Time> since_;
};

} // namespace net
