#pragma once

#include <optional>

namespace desktop {

// The network that this computer is in now, without its name.
struct Wifi {
  int channel{};
  int gigahertz{}; // 2, 5 or 6.
  int signal{};    // In dBm. -50 is good, and -75 is bad.
  int noise{};
  int megabits{}; // That it could carry at most.
};
// Can take a moment. Nothing without Wi-Fi, or where the system does not say it.
[[nodiscard]] std::optional<Wifi> currentWifi();

} // namespace desktop
