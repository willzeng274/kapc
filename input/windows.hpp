#pragma once

#include <windows.h>

namespace input {

// Marks the keys that kapc presses here, so that it does not take them for those of a person.
inline constexpr ULONG_PTR kFromUs = 0x6B617063; // "kapc"
// Scan codes of the extended keys have this in front in our table.
inline constexpr int kExtended = 0xE000;

} // namespace input
