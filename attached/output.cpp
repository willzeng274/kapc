#include "output.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iterator>

namespace attached {
namespace {

constexpr std::size_t kLength = 4;           // Bytes that say how long a picture is,
constexpr std::size_t kHead = kLength + 1;   // and one about it, as in helper.hpp.
constexpr std::byte kWhole{1};               // As helper.hpp says.
constexpr std::byte kH264{2};                // The same.
constexpr std::size_t kLargest = 64'000'000; // Nothing makes larger ones.
constexpr int kLargestSide = 16'384;         // No screen is larger.
constexpr int kLargestScale = 8;             // Phones have 2 or 3.

std::vector<std::string_view> split(std::string_view line, const char by) {
  std::vector<std::string_view> parts;
  while (true) {
    const auto end = line.find(by);
    parts.push_back(line.substr(0, end));
    if (end == std::string_view::npos) {
      return parts;
    }
    line.remove_prefix(end + 1);
  }
}

std::optional<int> toNumber(const std::string_view text, const int most) {
  int number{};
  const auto* const end = text.data() + text.size();
  const auto [rest, error] = std::from_chars(text.data(), end, number);
  return error == std::errc{} && rest == end && number > 0 && number <= most ? std::optional{number}
                                                                             : std::nullopt;
}

std::optional<Found> toFound(const std::string_view line) {
  constexpr std::size_t kParts = 7; // As in helper.hpp.
  const auto parts = split(line, '\t');
  if (parts.size() != kParts || parts[0].empty()) {
    return std::nullopt;
  }
  const auto width = toNumber(parts[2], kLargestSide);
  const auto height = toNumber(parts[3], kLargestSide);
  const auto scale = toNumber(parts[4], kLargestScale);
  if (!width || !height || !scale) {
    return std::nullopt;
  }
  return Found{.id = std::string{parts[0]},
               .byCable = parts[1] == "cable",
               .isElsewhere = parts[1] == "elsewhere",
               .pixels = {*width, *height},
               .scale = *scale,
               .system = std::string{parts[5]},
               .name = std::string{parts.back()}};
}

} // namespace

std::optional<std::vector<Found>> ListReader::read(const std::span<const std::byte> part) {
  std::ranges::transform(part, std::back_inserter(text_),
                         [](const auto each) { return static_cast<char>(each); });
  std::optional<std::vector<Found>> newest;
  while (true) {
    // An empty line ends it, and an empty list is only that.
    const auto end = text_.starts_with('\n') ? 0 : text_.find("\n\n");
    if (end == std::string::npos) {
      return newest;
    }
    newest.emplace();
    for (const auto line : split(std::string_view{text_}.substr(0, end), '\n')) {
      if (auto found = toFound(line)) {
        newest->push_back(std::move(*found));
      }
    }
    text_.erase(0, end == 0 ? 1 : end + 2);
  }
}

bool PictureReader::read(const std::span<const std::byte> part,
                         const std::function<void(video::Frame)>& onFrame) {
  bytes_.insert(bytes_.end(), part.begin(), part.end());
  std::size_t at = 0;
  while (bytes_.size() - at >= kHead) {
    std::uint32_t length{};
    for (std::size_t each = 0; each < kLength; ++each) {
      length |= std::to_integer<std::uint32_t>(bytes_[at + each]) << 8 * each;
    }
    if (length > kLargest) {
      return false;
    }
    if (bytes_.size() - at - kHead < length) {
      break;
    }
    const auto start = bytes_.begin() + static_cast<std::ptrdiff_t>(at + kHead);
    const auto about = bytes_[at + kLength];
    onFrame({.codec = (about & kH264) != std::byte{} ? video::Codec::h264 : video::Codec::hevc,
             .whole = (about & kWhole) != std::byte{},
             .bytes = {start, start + length}});
    at += kHead + length;
  }
  bytes_.erase(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(at));
  return true;
}

std::string escaped(const std::string_view text) {
  std::string result;
  for (const char each : text) {
    if (each == '\\') {
      result += "\\\\";
    } else if (each == '\n') {
      result += "\\n";
    } else if (each != '\r') {
      result += each;
    }
  }
  return result;
}

} // namespace attached
