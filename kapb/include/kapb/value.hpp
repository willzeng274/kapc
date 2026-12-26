#pragma once

#include <kapb/bytes.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Values that always take the same number of bytes.

namespace kapb {
namespace detail {

template <typename T>
concept Enumeration = std::is_enum_v<T>;

template <typename T> inline constexpr std::size_t kSizeOf = sizeof(T);
template <> inline constexpr std::size_t kSizeOf<bool> = 1;

template <std::integral T> bool storeValue(std::byte* to, const T value) {
  store(to, value);
  return true;
}
inline bool storeValue(std::byte* to, const bool value) {
  store<std::uint8_t>(to, value ? 1 : 0);
  return true;
}
template <Enumeration T> bool storeValue(std::byte* to, const T value) {
  store(to, static_cast<std::underlying_type_t<T>>(value));
  return isKnown(value);
}
template <std::integral T, std::size_t N>
bool storeValue(std::byte* to, const std::array<T, N>& values) {
  for (const T value : values) {
    store(to, value);
    to += sizeof(T);
  }
  return true;
}

template <std::integral T> bool loadValue(const std::byte* from, T& value) {
  value = load<T>(from);
  return true;
}
inline bool loadValue(const std::byte* from, bool& value) {
  const auto byte = load<std::uint8_t>(from);
  value = byte == 1;
  return byte <= 1;
}
template <Enumeration T> bool loadValue(const std::byte* from, T& value) {
  value = static_cast<T>(load<std::underlying_type_t<T>>(from));
  return isKnown(value);
}
template <std::integral T, std::size_t N>
bool loadValue(const std::byte* from, std::array<T, N>& values) {
  for (T& value : values) {
    value = load<T>(from);
    from += sizeof(T);
  }
  return true;
}

// A generated struct has a visit function, which passes each of its fields to one
// of these. They return false to stop.

class StructWriter {
public:
  explicit StructWriter(std::byte* to) : to_{to} {}
  template <typename T> bool operator()(const T& value) {
    const bool valid = storeValue(to_, value);
    to_ += kSizeOf<T>;
    return valid;
  }

private:
  std::byte* to_;
};

class StructReader {
public:
  explicit StructReader(const std::byte* from) : from_{from} {}
  template <typename T> bool operator()(T& value) {
    const bool valid = loadValue(from_, value);
    from_ += kSizeOf<T>;
    return valid;
  }

private:
  const std::byte* from_;
};

} // namespace detail
} // namespace kapb
