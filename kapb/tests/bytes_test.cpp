#include <kapb/bytes.hpp>

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <limits>

TEST_CASE("integers are little-endian") {
  std::array<std::byte, 4> bytes{};
  kapb::store<std::uint32_t>(bytes.data(), 0x01020304);
  CHECK(bytes == std::array{std::byte{4}, std::byte{3}, std::byte{2}, std::byte{1}});
  CHECK(kapb::load<std::uint32_t>(bytes.data()) == 0x01020304);
}

TEST_CASE_TEMPLATE("integers survive a round trip at any address", T, std::uint8_t, std::uint16_t,
                   std::uint32_t, std::uint64_t, std::int16_t, std::int32_t, std::int64_t) {
  std::array<std::byte, sizeof(T) + 1> bytes{};
  for (const T value : {std::numeric_limits<T>::min(), T{0}, T{1}, std::numeric_limits<T>::max()}) {
    for (const std::size_t offset : {std::size_t{0}, std::size_t{1}}) {
      kapb::store(bytes.data() + offset, value);
      CHECK(kapb::load<T>(bytes.data() + offset) == value);
    }
  }
}
