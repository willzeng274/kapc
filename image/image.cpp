#include <image/image.hpp>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace image {
namespace {

constexpr int kColours = 3;      // Red, green and blue.
constexpr int kJpegQuality = 80; // Of 100. Small letters can still be read.

// Claude looks at squares of this many pixels, and pays for each. Its usual models take no more
// than this of either. Those of OpenAI have larger squares and take more of them.
// https://platform.claude.com/docs/en/build-with-claude/vision
constexpr int kSquare = 28;
constexpr int kMostSquares = 1568;
constexpr int kLongestSide = 1568;

int squares(const video::Size size) {
  const auto along = [](const int side) { return (side + kSquare - 1) / kSquare; };
  return along(size.width) * along(size.height);
}

// Red, green and blue of each pixel.
using Colours = std::vector<std::uint8_t>;

// Each new pixel is the mean of those it covers, so thin lines do not disappear.
Colours scale(const video::Picture& picture, const Part& from, const video::Size to) {
  const auto pixels = video::toPixels(picture);
  const auto width = static_cast<std::size_t>(picture.size().width);
  Colours result;
  result.reserve(static_cast<std::size_t>(to.width) * static_cast<std::size_t>(to.height) *
                 kColours);
  const auto start = [](const int at, const int size, const int whole) {
    return static_cast<int>(static_cast<std::int64_t>(at) * whole / size);
  };
  for (int y = 0; y < to.height; ++y) {
    const int top = from.top + start(y, to.height, from.height);
    const int bottom = std::max(top + 1, from.top + start(y + 1, to.height, from.height));
    for (int x = 0; x < to.width; ++x) {
      const int left = from.left + start(x, to.width, from.width);
      const int right = std::max(left + 1, from.left + start(x + 1, to.width, from.width));
      std::array<std::uint32_t, kColours> sum{};
      for (int row = top; row < bottom; ++row) {
        for (int column = left; column < right; ++column) {
          const auto pixel =
              pixels[static_cast<std::size_t>(row) * width + static_cast<std::size_t>(column)];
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

Part all(const video::Picture& picture) {
  return {.width = picture.size().width, .height = picture.size().height};
}

} // namespace

video::Size sizeFor(const video::Size size) {
  const auto scaled = [&](const int longest) {
    const double smaller =
        std::min(1.0, static_cast<double>(longest) / std::max(size.width, size.height));
    return video::Size{std::max(1, static_cast<int>(std::lround(size.width * smaller))),
                       std::max(1, static_cast<int>(std::lround(size.height * smaller)))};
  };
  int longest = std::min(kLongestSide, std::max(size.width, size.height));
  while (squares(scaled(longest)) > kMostSquares) {
    --longest;
  }
  return scaled(longest);
}

Image toImage(const video::Picture& picture) {
  return toImage(picture, all(picture));
}

Image toImage(const video::Picture& picture, const Part& part) {
  const auto to = sizeFor({part.width, part.height});
  const auto pixels = scale(picture, part, to);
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

bool looksSame(const video::Picture& before, const video::Picture& after) {
  return looksSame(before, after, all(before));
}

bool looksSame(const video::Picture& before, const video::Picture& after, const Part& part) {
  if (before.size() != after.size()) {
    return false;
  }
  constexpr int kCell = 8;  // Pixels. About a letter, so that a single new one counts.
  constexpr int kNoise = 5; // Of 255
  const auto along = [](const int side) { return std::max(1, side / kCell); };
  const video::Size cells{along(part.width), along(part.height)};
  return std::ranges::equal(
      scale(before, part, cells), scale(after, part, cells),
      [](const int one, const int other) { return std::abs(one - other) <= kNoise; });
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

} // namespace image
