#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace desktop {

// When someone last used the mouse or the keyboard. What programs do with them counts too, but not
// what they only send to one window.
struct LastInput {
  std::chrono::milliseconds sinceMove{};
  std::chrono::milliseconds sincePress{}; // Of a key or a button.
  std::uint32_t front{};                  // The window where that goes, as elements::Window has it.
};
// Nothing if this system does not tell.
[[nodiscard]] std::optional<LastInput> lastInput();

} // namespace desktop
