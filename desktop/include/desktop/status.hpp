#pragma once

#include <optional>
#include <string>

namespace desktop {

// How this computer is, for others that want to use it.
struct Status {
  std::string system{}; // With its version, as people call it.
  bool isLocked{};
  std::optional<int> battery{}; // From 0 to 100. Nothing if there is none.
  bool isCharging{};
  bool operator==(const Status&) const = default;
};
[[nodiscard]] Status currentStatus();

} // namespace desktop
