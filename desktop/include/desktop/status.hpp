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
  bool followsSwipes{}; // Those of a trackpad that a program makes.
  // For a phone that a computer shares. Says which one it is, and nothing else about it.
  std::string phone{};
  bool byCable{};  // How that computer reaches it.
  bool isItself{}; // No computer is between, because an app on it does this.
  bool operator==(const Status&) const = default;
};
[[nodiscard]] Status currentStatus();

} // namespace desktop
