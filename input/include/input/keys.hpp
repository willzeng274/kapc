#pragma once

#include <cstdint>
#include <optional>

namespace input {

// A key by its place on the keyboard, whatever is printed on it. The numbers are
// those of USB keyboards, with the page in the upper half and the usage in the
// lower (HID Usage Tables, pages 0x07 and 0x0C).
using Key = std::uint32_t;

inline constexpr Key kFirstKey = 0x70004; // A
inline constexpr Key kCapsLock = 0x70039;
inline constexpr Key kNumLock = 0x70053;
inline constexpr Key kFirstModifier = 0x700E0; // Left Control
inline constexpr Key kLastModifier = 0x700E7;  // Right Command or Windows

[[nodiscard]] constexpr bool isModifier(const Key key) {
  return key >= kFirstModifier && key <= kLastModifier;
}

// macOS counts volume keys and the like separately from the others.
inline constexpr int kMedia = 0x100;

// The number that this system uses for a key, if it has it. A virtual key code
// on macOS, a scan code on Windows and an evdev code on Linux.
[[nodiscard]] std::optional<int> toCode(Key key);
[[nodiscard]] std::optional<Key> toKey(int code);

} // namespace input
