#include "native.hpp"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <thread>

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

  void write(const std::string& text) override {
    for (std::size_t at = 0; at < text.size();) {
      const auto letter = take(text, at);
      // Latin 1 has the same numbers, and the rest starts here.
      constexpr KeySym kUnicode = 0x01000000;
      constexpr KeySym kLatin = 0x100;
      const KeySym symbol = letter < kLatin ? letter : kUnicode | letter;
      const auto code = XKeysymToKeycode(display_, symbol);
      if (code != 0 && XkbKeycodeToKeysym(display_, code, 0, 0) == symbol) {
        tap(code);
      } else if (code != 0 && XkbKeycodeToKeysym(display_, code, 0, 1) == symbol) {
        const auto shift = XKeysymToKeycode(display_, XK_Shift_L);
        XTestFakeKeyEvent(display_, shift, True, CurrentTime);
        tap(code);
        XTestFakeKeyEvent(display_, shift, False, CurrentTime);
      } else {
        tapNew(symbol);
      }
      XFlush(display_);
    }
  }

private:
  // One letter of UTF-8.
  static KeySym take(const std::string& text, std::size_t& at) {
    const auto first = static_cast<unsigned char>(text[at++]);
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    KeySym letter = more == 0 ? first : first & (0x3FU >> more);
    for (int rest = 0; rest < more && at < text.size(); ++rest) {
      letter = letter << 6 | (static_cast<unsigned char>(text[at++]) & 0x3FU);
    }
    return letter;
  }

  void tap(const unsigned code) {
    XTestFakeKeyEvent(display_, code, True, CurrentTime);
    XTestFakeKeyEvent(display_, code, False, CurrentTime);
  }

  // No key has it, so one that has nothing gets it for a moment.
  void tapNew(KeySym symbol) {
    int first = 0;
    int last = 0;
    XDisplayKeycodes(display_, &first, &last);
    int wide = 0;
    auto* const symbols =
        XGetKeyboardMapping(display_, static_cast<KeyCode>(first), last - first + 1, &wide);
    int free = last;
    for (; free > first; --free) {
      const auto* const row = symbols + static_cast<std::ptrdiff_t>(free - first) * wide;
      if (std::all_of(row, row + wide, [](const KeySym each) { return each == NoSymbol; })) {
        break;
      }
    }
    XFree(symbols);
    // Programs hear of it on their own time.
    constexpr auto kUntilKnown = std::chrono::milliseconds{30};
    XChangeKeyboardMapping(display_, free, 1, &symbol, 1);
    XSync(display_, False);
    std::this_thread::sleep_for(kUntilKnown);
    tap(static_cast<unsigned>(free));
    XSync(display_, False);
    std::this_thread::sleep_for(kUntilKnown);
    KeySym nothing = NoSymbol;
    XChangeKeyboardMapping(display_, free, 1, &nothing, 1);
  }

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
