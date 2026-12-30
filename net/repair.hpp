#pragma once

#include <net/crypto.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace net {

// Forward error correction. A few packets more for a group of bytes, from which the other side
// works out what was lost, instead of waiting for it to be sent again. That takes a round trip and
// more.
//
// The group is cut into blocks of one span, and each repair is a sum of all of them, with other
// factors for each row. So any n repairs give back any n blocks (Reed-Solomon with a Cauchy matrix,
// as in RFC 5510). Pieces are no longer than a span, and each byte is only added to those that are
// whole spans away. So it does not matter where pieces begin and end: n lost ones never take more
// than n bytes of one sum.
inline constexpr std::size_t kMostBlocks = 32;
inline constexpr std::size_t kMostRepairs = 8;

struct Repair {
  std::uint64_t offset{}; // Of the group in its stream.
  std::size_t size{};     // Of the group.
  std::uint8_t row{};
  Bytes data; // One span.
};

[[nodiscard]] Repair makeRepair(std::uint64_t offset, ByteView group, std::size_t span,
                                std::uint8_t row);

// How many it takes so that nearly every group arrives whole at the first try.
[[nodiscard]] std::size_t repairsFor(std::size_t blocks, double loss);

// From where to where, in the group.
struct Gap {
  std::size_t start{};
  std::size_t end{};
};
// Fills the gaps. False if there are not enough repairs for that, all of the same group.
[[nodiscard]] bool fill(std::span<std::byte> group, std::span<const Gap> gaps,
                        std::span<const Repair> repairs);

} // namespace net
