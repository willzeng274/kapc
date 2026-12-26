#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace desktop {

// What the mouse pointer looks like.
struct Pointer {
  int width{};
  int height{};
  // The pixel that points.
  int left{};
  int top{};
  // Pixels for each unit that the mouse uses.
  int scale{1};
  std::vector<std::uint32_t> pixels; // 0xAARRGGBB, row by row
  bool operator==(const Pointer&) const = default;
};

// The one that is on the screen now, whichever program it belongs to.
[[nodiscard]] std::optional<Pointer> currentPointer();

} // namespace desktop
