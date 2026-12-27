#include "image.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace agent {
namespace {

constexpr int kColours = 3;
constexpr int kJpegQuality = 80; // Of 100. Small letters can still be read.

// Each new pixel is the mean of those it covers, so thin lines do not disappear.
std::vector<std::uint8_t> scale(const std::vector<std::uint32_t>& pixels, const video::Size from,
                                const video::Size to) {
  std::vector<std::uint8_t> result;
  result.reserve(static_cast<std::size_t>(to.width) * static_cast<std::size_t>(to.height) *
                 kColours);
  const auto start = [](const int at, const int size, const int whole) {
    return static_cast<int>(static_cast<std::int64_t>(at) * whole / size);
  };
  for (int y = 0; y < to.height; ++y) {
    const int top = start(y, to.height, from.height);
    const int bottom = std::max(top + 1, start(y + 1, to.height, from.height));
    for (int x = 0; x < to.width; ++x) {
      const int left = start(x, to.width, from.width);
      const int right = std::max(left + 1, start(x + 1, to.width, from.width));
      std::array<std::uint32_t, kColours> sum{};
      for (int row = top; row < bottom; ++row) {
        for (int column = left; column < right; ++column) {
          const auto pixel =
              pixels[static_cast<std::size_t>(row) * static_cast<std::size_t>(from.width) +
                     static_cast<std::size_t>(column)];
          sum[0] += pixel >> 16 & 0xFF;
          sum[1] += pixel >> 8 & 0xFF;
          sum[2] += pixel & 0xFF;
        }
      }
      const auto count = static_cast<std::uint32_t>((bottom - top) * (right - left));
      for (const auto each : sum) {
        result.push_back(static_cast<std::uint8_t>(each / count));
      }
    }
  }
  return result;
}

} // namespace

Image toImage(const video::Picture& picture, const int longestSide) {
  const auto from = picture.size();
  const double smaller =
      std::min(1.0, static_cast<double>(longestSide) / std::max(from.width, from.height));
  const video::Size to{std::max(1, static_cast<int>(from.width * smaller)),
                       std::max(1, static_cast<int>(from.height * smaller))};
  const auto pixels = scale(video::toPixels(picture), from, to);
  Image image{.jpeg = {}, .size = to};
  const auto write = [](void* const context, void* const data, const int size) {
    static_cast<std::string*>(context)->append(static_cast<const char*>(data),
                                               static_cast<std::size_t>(size));
  };
  if (stbi_write_jpg_to_func(write, &image.jpeg, to.width, to.height, kColours, pixels.data(),
                             kJpegQuality) == 0) {
    throw std::runtime_error{"the picture could not be written"};
  }
  return image;
}

std::string toBase64(const std::string& bytes) {
  constexpr std::string_view kDigits =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string text;
  text.reserve((bytes.size() + 2) / 3 * 4);
  for (std::size_t at = 0; at < bytes.size(); at += 3) {
    const auto byte = [&](const std::size_t next) {
      return at + next < bytes.size() ? static_cast<unsigned char>(bytes[at + next]) : 0U;
    };
    const unsigned three = byte(0) << 16 | byte(1) << 8 | byte(2);
    text += kDigits[three >> 18];
    text += kDigits[three >> 12 & 0x3F];
    text += at + 1 < bytes.size() ? kDigits[three >> 6 & 0x3F] : '=';
    text += at + 2 < bytes.size() ? kDigits[three & 0x3F] : '=';
  }
  return text;
}

} // namespace agent
