#include <input/stop_key.hpp>

#include <desktop/portal.hpp>

#include <X11/Xlib.h>
#include <X11/keysym.h>

namespace input {
namespace {

// Caps Lock and Num Lock count as modifiers too.
constexpr unsigned kLocks[]{0, LockMask, Mod2Mask, LockMask | Mod2Mask};
constexpr unsigned kModifiers = ControlMask | Mod1Mask | Mod4Mask;

bool isRefused = false;

} // namespace

struct StopKey::State {
  // Wayland does not tell a program about keys that are meant for others.
  Display* display{desktop::usesWayland() ? nullptr : XOpenDisplay(nullptr)};
  bool works{};
};

StopKey::StopKey() : state_{std::make_unique<State>()} {
  auto* const display = state_->display;
  if (display == nullptr) {
    return;
  }
  isRefused = false;
  auto* const before = XSetErrorHandler([](Display*, XErrorEvent*) {
    isRefused = true;
    return 0;
  });
  for (const auto locks : kLocks) {
    XGrabKey(display, XKeysymToKeycode(display, XK_Escape), kModifiers | locks,
             DefaultRootWindow(display), True, GrabModeAsync, GrabModeAsync);
  }
  XSync(display, False);
  XSetErrorHandler(before);
  state_->works = !isRefused;
}
StopKey::~StopKey() {
  if (state_->display != nullptr) {
    XCloseDisplay(state_->display);
  }
}
bool StopKey::works() const {
  return state_->works;
}
bool StopKey::wasPressed() {
  bool pressed = false;
  while (state_->display != nullptr && XPending(state_->display) > 0) {
    XEvent event;
    XNextEvent(state_->display, &event);
    pressed |= event.type == KeyPress;
  }
  return pressed;
}

} // namespace input
