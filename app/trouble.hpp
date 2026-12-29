#pragma once

#include <net/link.hpp>

#include <chrono>
#include <cstdint>
#include <optional>

namespace app {

// Why the screen of another computer does not feel like the one here.
struct Trouble {
  enum class What : std::uint8_t {
    none,
    silent, // Nothing arrives.
    narrow, // The network carries little. In kilobits per second.
    late,   // In milliseconds.
  };
  What what{};
  int amount{};
  // Known reasons for it. Neither changes whether there is any.
  bool slowWifiHere{};
  bool slowWifiThere{};
  bool operator==(const Trouble&) const = default;
};

// So that a single late packet says nothing, and what is said can be read.
class TroubleWatch {
public:
  struct Signs {
    std::chrono::microseconds quiet{}; // Since anything arrived, while something has to.
    int kilobits{};                    // 0 if that is not known.
    std::chrono::microseconds late{};
  };
  [[nodiscard]] Trouble look(const Signs& signs, net::Time now);

private:
  Trouble shown_{};
  std::optional<net::Time> since_{};
  net::Time lastAt_{};
};

} // namespace app
