#pragma once

#include <video/picture.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

// Four colours, one in each corner, with a square that moves.
inline std::vector<std::uint32_t> pixels(const video::Size size, const int step) {
  std::vector<std::uint32_t> result;
  for (int y = 0; y < size.height; ++y) {
    for (int x = 0; x < size.width; ++x) {
      const bool right = x >= size.width / 2;
      const bool low = y >= size.height / 2;
      const bool square = x / 16 == step && y / 16 == 2;
      result.push_back(square  ? 0xFF000000
                       : low   ? (right ? 0xFF3060C0 : 0xFFFFFFFF)
                       : right ? 0xFF20A040
                               : 0xFFC03020);
    }
  }
  return result;
}

inline int difference(const std::uint32_t one, const std::uint32_t other) {
  int most = 0;
  for (const int shift : {0, 8, 16}) {
    most = std::max(most, std::abs(static_cast<int>(one >> shift & 0xFF) -
                                   static_cast<int>(other >> shift & 0xFF)));
  }
  return most;
}

// Colours next to an edge are mixed, so a few pixels may differ a lot.
inline bool looksLike(const video::Picture& picture, const std::vector<std::uint32_t>& expected) {
  const auto actual = toPixels(picture);
  REQUIRE(actual.size() == expected.size());
  std::size_t wrong = 0;
  for (std::size_t at = 0; at < actual.size(); ++at) {
    wrong += difference(actual[at], expected[at]) > 12 ? 1 : 0;
  }
  return wrong < actual.size() / 50;
}
