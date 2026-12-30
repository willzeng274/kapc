#pragma once

#include <windows.h>

namespace input {

// Marks the keys that kapc presses here, so that it does not take them for those of a person.
inline constexpr ULONG_PTR kFromUs = 0x6B617063; // "kapc"
// Scan codes of the extended keys have this in front in our table.
inline constexpr int kExtended = 0xE000;

// The code in our table for what a keyboard hook tells. It marks some keys differently from how
// they are pressed: right Shift is extended there, and Num Lock is, but not Pause.
[[nodiscard]] constexpr int codeOfHook(const DWORD scan, const DWORD key, const bool isExtended) {
  constexpr int kPause = kExtended | 0x45;
  constexpr int kSharedCode = 0x45;
  switch (key) {
  case VK_PAUSE:
    return kPause;
  case VK_NUMLOCK:
    return kSharedCode;
  case VK_RSHIFT:
    return static_cast<int>(scan);
  default:
    return isExtended ? kExtended | static_cast<int>(scan) : static_cast<int>(scan);
  }
}

} // namespace input
