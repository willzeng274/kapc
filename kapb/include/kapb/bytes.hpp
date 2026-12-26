#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstring>

namespace kapb {

// Integers are little-endian on the wire, like every machine this runs on, so
// they are only copied. They can sit at any address.
static_assert(std::endian::native == std::endian::little);

template <std::integral T> [[nodiscard]] T load(const std::byte* from) noexcept {
  T value;
  std::memcpy(&value, from, sizeof(T));
  return value;
}

template <std::integral T> void store(std::byte* to, const T value) noexcept {
  std::memcpy(to, &value, sizeof(T));
}

} // namespace kapb
