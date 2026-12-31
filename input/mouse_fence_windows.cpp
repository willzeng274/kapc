#include <input/mouse_fence.hpp>

#include <cmath>

#include <windows.h>

namespace input {

// Windows forgets it when another program comes to the front, and so does whoever made this.
struct MouseFence::State {};

MouseFence::MouseFence(const Area& area, OnStopped) {
  const RECT place{.left = std::lround(area.left),
                   .top = std::lround(area.top),
                   .right = std::lround(area.left + area.width),
                   .bottom = std::lround(area.top + area.height)};
  ClipCursor(&place);
}

MouseFence::~MouseFence() {
  ClipCursor(nullptr);
}

} // namespace input
