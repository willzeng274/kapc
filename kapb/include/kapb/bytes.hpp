#pragma once

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <utility>

namespace kapb {

// Integers are little-endian on the wire, because every machine we target is.
// The bytes can sit at any address, so a message is read where it was received.

template <std::integral T> [[nodiscard]] T load(const std::byte* from) noexcept {
  std::array<std::byte, sizeof(T)> bytes;
  std::memcpy(bytes.data(), from, sizeof(T));
  if constexpr (std::endian::native == std::endian::big) {
    for (std::size_t low = 0, high = sizeof(T) - 1; low < high; ++low, --high) {
      std::swap(bytes[low], bytes[high]);
    }
  }
  return std::bit_cast<T>(bytes);
}

template <std::integral T> void store(std::byte* to, const T value) noexcept {
  auto bytes = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
  if constexpr (std::endian::native == std::endian::big) {
    for (std::size_t low = 0, high = sizeof(T) - 1; low < high; ++low, --high) {
      std::swap(bytes[low], bytes[high]);
    }
  }
  std::memcpy(to, bytes.data(), sizeof(T));
}

} // namespace kapb
