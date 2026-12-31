#pragma once

#include <chrono>

// How fast a window is used that nobody looks at.

namespace behind {

// Programs do not notice a click or a key that is over at once.
constexpr std::chrono::milliseconds kHold{30};
// Programs look at the mouse once for each picture, and most screens show 60 in a second.
constexpr std::chrono::milliseconds kFrame{16};
// A drag takes a third of a second, so that programs see where it goes on its way.
constexpr int kDragSteps = 20;

} // namespace behind
