#include "native.hpp"

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>

#include <cmath>
#include <cstdlib>

namespace input {
namespace {

// X11 numbers keys like evdev, but 8 higher.
constexpr int kFirstCode = 8;

class X11 final : public Injector::Native {
public:
  explicit X11(Display* const display) : display_{display} {}
  ~X11() override { XCloseDisplay(display_); }

  void move(const double x, const double y, const std::set<Button>&) override {
    constexpr int kAnyScreen = -1;
    XTestFakeMotionEvent(display_, kAnyScreen, static_cast<int>(std::floor(x)),
                         static_cast<int>(std::floor(y)), CurrentTime);
    XFlush(display_);
  }

  void button(const Button button, const bool down, int) override {
    // 4 to 7 are the wheel.
    constexpr unsigned kNumbers[]{0, 1, 3, 2, 8, 9};
    press(kNumbers[static_cast<std::size_t>(button)], down);
  }

  void scroll(const int right, const int down, bool) override {
    turn(down_, down, 4, 5);
    turn(right_, right, 6, 7);
  }

  void key(const int code, Key, const bool down, const bool repeats) override {
    // The server repeats a key that stays down by itself.
    if (!repeats) {
      XTestFakeKeyEvent(display_, static_cast<unsigned>(code + kFirstCode), down ? True : False,
                        CurrentTime);
      XFlush(display_);
    }
  }

private:
  void press(const unsigned number, const bool down) {
    XTestFakeButtonEvent(display_, number, down ? True : False, CurrentTime);
    XFlush(display_);
  }

  // The wheel only makes whole steps, so the rest is kept for the next time.
  void turn(int& rest, const int by, const unsigned back, const unsigned forth) {
    rest += by;
    for (; std::abs(rest) >= kScrollStep; rest -= rest > 0 ? kScrollStep : -kScrollStep) {
      const auto number = rest > 0 ? forth : back;
      press(number, true);
      press(number, false);
    }
  }

  Display* display_;
  int down_{};
  int right_{};
};

} // namespace

std::unique_ptr<Injector::Native> Injector::Native::make() {
  auto* const display = XOpenDisplay(nullptr);
  int ignored = 0;
  if (display == nullptr ||
      XTestQueryExtension(display, &ignored, &ignored, &ignored, &ignored) == False) {
    return nullptr;
  }
  return std::make_unique<X11>(display);
}

} // namespace input
