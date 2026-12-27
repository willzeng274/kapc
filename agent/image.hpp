#pragma once

#include <video/picture.hpp>

#include <string>

namespace agent {

struct Image {
  std::string jpeg;
  video::Size size{};
};

// Not larger than models look at anyway, on its longer side. More would only cost more.
inline constexpr int kLongestSide = 1568;

[[nodiscard]] Image toImage(const video::Picture& picture, int longestSide = kLongestSide);
[[nodiscard]] std::string toBase64(const std::string& bytes);

} // namespace agent
