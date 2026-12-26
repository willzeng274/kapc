#include "scrolling.hpp"

#include <input/injector.hpp>

#include <SDL3/SDL_timer.h>

#include <cmath>

namespace app {

Scroll toScroll(const SDL_MouseWheelEvent& wheel) {
#ifdef __APPLE__
  // SDL gives a tenth of the pixels for a trackpad, and whole steps for a wheel.
  constexpr float kPixels = 10;
  // A trackpad can move by whole steps too, but not only.
  constexpr Uint64 kGesture = SDL_MS_TO_NS(500);
  static Uint64 smoothUntil = 0;
  if (wheel.x != std::round(wheel.x) || wheel.y != std::round(wheel.y)) {
    smoothUntil = wheel.timestamp + kGesture;
  }
  const bool smooth = wheel.timestamp < smoothUntil;
  const float units =
      smooth ? kPixels * input::kScrollStep / input::kPixelsInStep : input::kScrollStep;
#else
  const bool smooth = false;
  const float units = input::kScrollStep;
#endif
  return {.right = static_cast<int>(std::lround(wheel.x * units)),
          .down = static_cast<int>(std::lround(-wheel.y * units)),
          .smooth = smooth};
}

} // namespace app
