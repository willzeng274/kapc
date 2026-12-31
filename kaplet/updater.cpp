#include "updater.hpp"

#include "update.hpp"

#include <journal/journal.hpp>

#include <chrono>
#include <exception>

namespace kaplet {

bool Updater::look(const bool isQuiet, const net::Time now) {
  using namespace std::chrono_literals;
  // The question is small, and nobody waits for the answer.
  constexpr auto kLookEvery = 1h;
  // This only looks at a file here.
  constexpr auto kLookIfReplacedEvery = 1min;
  if (looking_.valid() && looking_.wait_for(0s) == std::future_status::ready) {
    try {
      isReady_ = looking_.get();
      journal::write("looked_for_update", {{"new", isReady_}});
    } catch (const std::exception& error) { // Such as without a network. The next time will do.
      journal::write("looked_for_update", {{"failed", error.what()}});
    }
  }
  if (now >= lookAt_ && !looking_.valid() && !isReady_) {
    isReady_ = wasReplaced();
    const bool looks = !isReady_ && isQuiet && canUpdateAlone();
    lookAt_ = now + (looks ? net::Clock::duration{kLookEvery} : kLookIfReplacedEvery);
    if (looks) {
      looking_ = std::async(std::launch::async, update);
    }
  }
  if (!isReady_ || !isQuiet) {
    return false;
  }
  write_("There is a new version. Starting again.");
  return true;
}

} // namespace kaplet
