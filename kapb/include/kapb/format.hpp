#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace kapb {

// A message is a header, a fixed part and a tail.
//
//   u16  schema number
//   u16  message number
//   u16  size of the fixed part
//   ...  the fixed part: every field in the order it is declared, with no gaps
//   ...  the tail: the contents of each string, bytes and list, in the same order
//
// A string, bytes or list has a u32 in the fixed part, which says how many
// bytes or elements it has in the tail. So every field has a known position.
//
// Newer versions of a message may only add fields at the end. A computer that
// does not know them skips the rest of the fixed part and of the tail.

inline constexpr std::size_t kSchemaOffset = 0;
inline constexpr std::size_t kMessageOffset = kSchemaOffset + sizeof(std::uint16_t);
inline constexpr std::size_t kFixedSizeOffset = kMessageOffset + sizeof(std::uint16_t);
inline constexpr std::size_t kHeaderSize = kFixedSizeOffset + sizeof(std::uint16_t);

// The most the header can describe.
inline constexpr std::uint32_t kLargestFixedPart = std::numeric_limits<std::uint16_t>::max();
inline constexpr std::uint32_t kLengthSize = sizeof(std::uint32_t);

} // namespace kapb
