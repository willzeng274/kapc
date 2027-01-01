#pragma once

#include <video/codec.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What a helper writes, which comes in parts of any size.
namespace attached {

struct Found {
  std::string id;
  bool byCable{};
  bool isElsewhere{}; // On another network.
  video::Size pixels;
  int scale{1};
  std::string system;
  std::string name;
  bool operator==(const Found&) const = default;
};

class ListReader {
public:
  // The newest list, if one is complete.
  [[nodiscard]] std::optional<std::vector<Found>> read(std::span<const std::byte> part);

private:
  std::string text_;
};

class PictureReader {
public:
  // False if this is not what a helper writes.
  bool read(std::span<const std::byte> part, const std::function<void(video::Frame)>& onFrame);

private:
  std::vector<std::byte> bytes_;
};

// As a part of a command, on one line.
[[nodiscard]] std::string escaped(std::string_view text);

} // namespace attached
