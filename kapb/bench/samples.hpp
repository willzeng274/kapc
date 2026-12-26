#pragma once

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <string_view>
#include <vector>

// The same values for every format.

namespace samples {

struct Event {
  std::uint64_t time;
  std::uint8_t kind;
  std::uint16_t code;
  std::int32_t x;
  std::int32_t y;
};

inline constexpr std::uint64_t kSession = 0x1122334455667788;
inline constexpr std::uint64_t kFrame = 123456;
inline constexpr std::uint16_t kIndex = 7;
inline constexpr std::uint16_t kCount = 42;
inline constexpr std::uint32_t kVersion = 3;
inline constexpr std::string_view kName = "Someone's laptop";
inline constexpr std::string_view kSystem = "macOS 26.4";

inline std::vector<Event> events(const std::size_t count) {
  std::vector<Event> result;
  for (std::size_t at = 0; at < count; ++at) {
    const auto step = static_cast<std::int32_t>(at);
    result.push_back({.time = 1'000'000 + at,
                      .kind = static_cast<std::uint8_t>(1 + at % 4),
                      .code = static_cast<std::uint16_t>(at),
                      .x = 100 + step,
                      .y = -step});
  }
  return result;
}

inline std::vector<std::uint8_t> bytes(const std::size_t count) {
  std::vector<std::uint8_t> result(count);
  std::iota(result.begin(), result.end(), std::uint8_t{0});
  return result;
}

} // namespace samples
