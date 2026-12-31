#include <input/mouse_fence.hpp>

#include <X11/Xlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <utility>

namespace input {

// X11 only does this for a program that takes the mouse from all others, so the pointer is put back
// whenever it got out. Wayland does not let a program do it, and there it can leave.
struct MouseFence::State {
  Area area;
  OnStopped onStopped;
  std::atomic<bool> isOver{};
  std::thread thread{};

  void run() const {
    // Several times for each picture, so that nobody sees the pointer move away.
    constexpr std::chrono::milliseconds kLookEvery{4};
    const std::unique_ptr<Display, int (*)(Display*)> display{XOpenDisplay(nullptr),
                                                              &XCloseDisplay};
    if (!display) {
      return;
    }
    const auto root = DefaultRootWindow(display.get());
    const int left = static_cast<int>(area.left);
    const int top = static_cast<int>(area.top);
    const int right = left + std::max(static_cast<int>(area.width) - 1, 0);
    const int bottom = top + std::max(static_cast<int>(area.height) - 1, 0);
    while (!isOver) {
      Window window{};
      int x = left;
      int y = top;
      int ignored = 0;
      unsigned buttons = 0;
      XQueryPointer(display.get(), root, &window, &window, &x, &y, &ignored, &ignored, &buttons);
      const int wantedX = std::clamp(x, left, right);
      const int wantedY = std::clamp(y, top, bottom);
      if (wantedX != x || wantedY != y) {
        XWarpPointer(display.get(), None, root, 0, 0, 0, 0, wantedX, wantedY);
        XFlush(display.get());
        onStopped(wantedX, wantedY);
      }
      std::this_thread::sleep_for(kLookEvery);
    }
  }
};

MouseFence::MouseFence(const Area& area, OnStopped onStopped) : state_{std::make_unique<State>()} {
  state_->area = area;
  state_->onStopped = std::move(onStopped);
  if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
    state_->thread = std::thread{[state = state_.get()] { state->run(); }};
  }
}

MouseFence::~MouseFence() {
  state_->isOver = true;
  if (state_->thread.joinable()) {
    state_->thread.join();
  }
}

} // namespace input
