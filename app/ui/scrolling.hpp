#pragma once

#include <SDL3/SDL_events.h>

namespace app {

struct Scroll {
  int right{};
  int down{};
  bool smooth{};
};

// In the units of input::Injector.
[[nodiscard]] Scroll toScroll(const SDL_MouseWheelEvent& wheel);

} // namespace app
