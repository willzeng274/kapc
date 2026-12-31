#include <input/mouse_hold.hpp>

#include <X11/Xlib.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <utility>

namespace input {

// Puts the pointer back again and again, and counts how far it got meanwhile.
struct MouseHold::State {
  OnMove onMove;
  std::atomic<bool> isOver{};
  std::thread thread{};

  void run(const int x, const int y) const {
    // Several times for each picture, so that nobody sees the pointer move away.
    constexpr std::chrono::milliseconds kLookEvery{4};
    const std::unique_ptr<Display, int (*)(Display*)> display{XOpenDisplay(nullptr),
                                                              &XCloseDisplay};
    if (!display) {
      return;
    }
    const auto root = DefaultRootWindow(display.get());
    const auto putBack = [&] {
      XWarpPointer(display.get(), None, root, 0, 0, 0, 0, x, y);
      XFlush(display.get());
    };
    putBack();
    while (!isOver) {
      std::this_thread::sleep_for(kLookEvery);
      Window window{};
      int nowX = x;
      int nowY = y;
      int ignored = 0;
      unsigned buttons = 0;
      XQueryPointer(display.get(), root, &window, &window, &nowX, &nowY, &ignored, &ignored,
                    &buttons);
      if (nowX != x || nowY != y) {
        putBack();
        onMove(nowX - x, nowY - y);
      }
    }
  }
};

MouseHold::MouseHold(const double x, const double y, OnMove onMove)
    : state_{std::make_unique<State>()} {
  state_->onMove = std::move(onMove);
  state_->thread = std::thread{[state = state_.get(), left = static_cast<int>(x),
                                top = static_cast<int>(y)] { state->run(left, top); }};
}

MouseHold::~MouseHold() {
  state_->isOver = true;
  state_->thread.join();
}

bool MouseHold::isPossible() {
  return std::getenv("WAYLAND_DISPLAY") == nullptr;
}

} // namespace input
