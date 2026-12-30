#pragma once

#include <cstdint>

namespace session {

// Of what one computer sees and does of the other. Nothing goes on while either
// wants that.
struct Pause {
  bool byUs{};
  bool byThem{};
  [[nodiscard]] bool isOn() const { return byUs || byThem; }
  bool operator==(const Pause&) const = default;
};

enum class Access : std::uint8_t { none, asked, allowed, refused };

// What the other computer may do here once it may use this one, each for itself.
struct May {
  bool screen{true}; // See it, and hear what plays.
  bool mouse{true};
  bool keys{true};
  bool clipboard{true};
  bool share{}; // Let others do as much as it may itself.
  bool shell{}; // Run commands.
  [[nodiscard]] bool anyInput() const { return mouse || keys; }
  [[nodiscard]] bool allInput() const { return mouse && keys; }
  bool operator==(const May&) const = default;
};

// Everything that decides what the other computer can do here now.
struct Standing {
  Access access{};
  May may{};
  Pause pause{};
  bool keepsInput{}; // The person here keeps the mouse and the keyboard.
};

enum class Right : std::uint8_t { no, paused, yes };

// What follows from that. Nothing else decides it.
struct Rights {
  Right screen{};
  Right mouse{};
  Right keys{};
  Right clipboard{};
  Right voice{}; // Speak here.
  Right look{};  // Read windows and what is in them.
  Right act{};   // Use them.
  bool operator==(const Rights&) const = default;
};

[[nodiscard]] constexpr Rights rightsOf(const Standing& standing) {
  const auto& may = standing.may;
  const auto right = [&](const bool isAllowed) {
    if (standing.access != Access::allowed || !isAllowed) {
      return Right::no;
    }
    return standing.pause.isOn() ? Right::paused : Right::yes;
  };
  return {.screen = right(may.screen),
          .mouse = right(may.mouse && !standing.keepsInput),
          .keys = right(may.keys && !standing.keepsInput),
          .clipboard = right(may.clipboard),
          .voice = right(true),
          .look = right(may.screen),
          .act = right(may.screen && may.allInput() && !standing.keepsInput)};
}

} // namespace session
