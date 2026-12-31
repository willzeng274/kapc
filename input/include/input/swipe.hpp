#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include <input/keys.hpp>

namespace input {

// Several fingers over a trackpad, as for all windows or the next desktop.
enum class Swipe : std::uint8_t { up, down, left, right };

// The shortcut that does the same on a system with this name, with the modifiers first. Empty if
// there is none that is the same everywhere.
[[nodiscard]] std::vector<Key> shortcutFor(Swipe swipe, std::string_view system);

// What a trackpad tells about one, again and again.
struct SwipeMove {
  enum class Phase : std::uint8_t { begin = 1, change, end };
  Phase phase{};
  bool isVertical{};
  double way{};   // Where 1 is all of the way. Up and right are positive.
  double speed{}; // At the end, in a second.

  // Whether one that ends here goes all of the way. Otherwise all goes back to where it was.
  [[nodiscard]] bool isMeant() const;
};

// Says once for each swipe where it goes.
class SwipeReader {
public:
  std::optional<Swipe> read(const SwipeMove& move);

private:
  bool isDone_{true};
};

} // namespace input
