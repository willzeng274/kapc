#pragma once

#include <algorithm>
#include <cstdint>

namespace desktop {

// Drawing multiplies colours by how solid they are, from 0 to 255. This undoes it,
// and gives 0xAARRGGBB.
[[nodiscard]] inline std::uint32_t withColours(const std::uint32_t multiplied,
                                               const std::uint32_t alpha) {
  constexpr std::uint32_t kFull = 255; // A byte for each colour.
  std::uint32_t result = alpha << 24;
  for (const unsigned shift : {0U, 8U, 16U}) {
    const auto colour = multiplied >> shift & kFull;
    result |= (alpha == 0 ? 0 : std::min(colour * kFull / alpha, kFull)) << shift;
  }
  return result;
}

} // namespace desktop
