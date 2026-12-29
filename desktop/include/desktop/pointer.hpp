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

// What it looks like now, whichever program it belongs to. A hidden one may still have a shape.
[[nodiscard]] std::optional<Pointer> currentPointer();

struct PointerPlace {
  double x{}; // On the desktop.
  double y{};
  bool isHidden{}; // As in games, or while someone types.
  bool operator==(const PointerPlace&) const = default;
};
// Nothing if the system does not say, as with Wayland.
[[nodiscard]] std::optional<PointerPlace> pointerPlace();

} // namespace desktop
