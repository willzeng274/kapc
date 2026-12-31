#include <input/swipe.hpp>

#include <cmath>

namespace input {
namespace {

// Of all of the way. Fingers that only rest on the trackpad stay below it.
constexpr double kFarEnough = 0.1;

} // namespace

bool SwipeMove::isMeant() const {
  constexpr double kSoon = 0.1; // In seconds. Whoever flicks back does not get all of the way back.
  const double there = way + speed * kSoon;
  return std::abs(there) >= kFarEnough && std::signbit(there) == std::signbit(way);
}

std::vector<Key> shortcutFor(const Swipe swipe, const std::string_view system) {
  constexpr Key kControl = 0x700E0;
  constexpr Key kWindows = 0x700E3;
  constexpr Key kTab = 0x7002B;
  constexpr Key kRight = 0x7004F;
  constexpr Key kLeft = 0x70050;
  constexpr Key kDown = 0x70051;
  constexpr Key kUp = 0x70052;
  const bool isMac = system.starts_with("macOS");
  if (!isMac && !system.starts_with("Windows")) {
    return {};
  }
  switch (swipe) {
  case Swipe::up:
    return isMac ? std::vector{kControl, kUp} : std::vector{kWindows, kTab};
  case Swipe::down:
    return isMac ? std::vector{kControl, kDown} : std::vector{kWindows, kTab};
  case Swipe::left:
  case Swipe::right: {
    const auto arrow = swipe == Swipe::left ? kLeft : kRight;
    return isMac ? std::vector{kControl, arrow} : std::vector{kControl, kWindows, arrow};
  }
  }
  return {};
}

std::optional<Swipe> SwipeReader::read(const SwipeMove& move) {
  if (move.phase == SwipeMove::Phase::begin) {
    isDone_ = false;
  }
  if (isDone_ || std::abs(move.way) < kFarEnough) {
    return std::nullopt;
  }
  isDone_ = true;
  const bool isPositive = move.way > 0;
  return move.isVertical ? (isPositive ? Swipe::up : Swipe::down)
                         : (isPositive ? Swipe::right : Swipe::left);
}

} // namespace input
