#include <session/courtesy.hpp>

#include <algorithm>

namespace session {
namespace {

using namespace std::chrono_literals;

constexpr auto kLookEvery = 100ms; // Faster than someone moves from the mouse to a key.
// Someone who is away for so long does not come back to the middle of a word.
constexpr auto kAway = 60s;
// Whoever used a window just now still does.
constexpr auto kStillThere = 3s;
// What a program did with the mouse of the person can take this long to be counted.
constexpr auto kEcho = 150ms;
// After that it does not use a window any more, and nobody has to take it over.
constexpr auto kDone = 10s;

} // namespace

void Courtesy::look(const net::Time now) {
  lookAt_ = now + kLookEvery;
  const auto last = look_();
  if (!last) {
    return;
  }
  const auto take = [&](net::Time& known, const std::chrono::milliseconds since) {
    // Times are not exact, and the same one must not count twice.
    if (const auto at = now - since; at > known + kEcho / 2 && at > usedAt_ + kEcho) {
      known = at;
    }
  };
  take(person_.moved, last->sinceMove);
  take(person_.pressed, last->sincePress);
  person_.front = last->front;
  if (last->front == window_) {
    leftAt_ = now;
  }
}

bool Courtesy::mayUse(const std::optional<std::uint32_t> window, const net::Time now) {
  const auto next = window.value_or(0);
  const bool isNew = window_ != next || now - programAt_ > kDone;
  look(now);
  if (isNew && !isYielding_) {
    const auto began = now - kStillThere;
    from_ = std::max(from_, began);
  }
  if (!isYielding_) { // Otherwise it stays with what the person has.
    window_ = next;
    programAt_ = now;
  }
  update(now);
  return !isYielding_;
}

bool Courtesy::isWorking(const net::Time now) const {
  return window_ && (isYielding_ || now - programAt_ <= kDone);
}

void Courtesy::used(const net::Time now) {
  usedAt_ = now;
}

void Courtesy::yield(const net::Time now) {
  isYielding_ = true;
  person_.pressed = now;
  leftAt_ = now;
}

void Courtesy::goOn(const net::Time now) {
  isYielding_ = false;
  from_ = now + kEcho; // Also the click that said so.
}

std::chrono::milliseconds Courtesy::quiet(const net::Time now) const {
  const auto last = std::max(person_.moved, person_.pressed);
  return last == net::Time::min()
             ? std::chrono::milliseconds::max()
             : std::chrono::duration_cast<std::chrono::milliseconds>(now - last);
}

net::Time Courtesy::update(const net::Time now) {
  if (!window_) {
    return net::Time::max(); // It did nothing yet.
  }
  if (now >= lookAt_) {
    look(now);
  }
  if (isYielding_) {
    // Or they went on somewhere else.
    if (quiet(now) >= kAway || (window() != 0 && now - leftAt_ >= kAway)) {
      goOn(now);
    }
  } else if (now - programAt_ <= kDone) {
    const bool isMouse = *window_ == 0;
    const bool pressed = person_.pressed > from_ && (isMouse || person_.front == *window_);
    isYielding_ = pressed || (isMouse && person_.moved > from_);
  } else {
    return net::Time::max();
  }
  return lookAt_;
}

} // namespace session
