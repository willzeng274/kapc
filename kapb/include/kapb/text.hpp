#pragma once

#include <cstddef>
#include <string_view>

namespace kapb {

// Well-formed UTF-8, as listed in table 3-7 of the Unicode Standard. That
// leaves out overlong forms, surrogates and anything past U+10FFFF.
[[nodiscard]] constexpr bool isUtf8(const std::string_view text) noexcept {
  const auto byte = [&](const std::size_t at) { return static_cast<unsigned char>(text[at]); };
  const auto within = [&](const std::size_t at, const unsigned low, const unsigned high) {
    return at < text.size() && byte(at) >= low && byte(at) <= high;
  };
  std::size_t at = 0;
  while (at < text.size()) {
    const unsigned first = byte(at);
    if (first <= 0x7F) {
      at += 1;
    } else if (first >= 0xC2 && first <= 0xDF) {
      if (!within(at + 1, 0x80, 0xBF)) {
        return false;
      }
      at += 2;
    } else if (first >= 0xE0 && first <= 0xEF) {
      const unsigned low = first == 0xE0 ? 0xA0 : 0x80;
      const unsigned high = first == 0xED ? 0x9F : 0xBF;
      if (!within(at + 1, low, high) || !within(at + 2, 0x80, 0xBF)) {
        return false;
      }
      at += 3;
    } else if (first >= 0xF0 && first <= 0xF4) {
      const unsigned low = first == 0xF0 ? 0x90 : 0x80;
      const unsigned high = first == 0xF4 ? 0x8F : 0xBF;
      if (!within(at + 1, low, high) || !within(at + 2, 0x80, 0xBF) ||
          !within(at + 3, 0x80, 0xBF)) {
        return false;
      }
      at += 4;
    } else {
      return false;
    }
  }
  return true;
}

} // namespace kapb
