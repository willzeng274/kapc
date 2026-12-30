#include "repair.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace net {
namespace {

// ---- numbers of one byte, GF(256) ----

struct Tables {
  std::array<std::uint8_t, 512> power{}; // Twice, so that two logarithms can be added.
  std::array<std::uint8_t, 256> logarithm{};
};

constexpr Tables makeTables() {
  constexpr unsigned kPolynomial = 0x11D;
  Tables tables;
  unsigned value = 1;
  for (std::size_t each = 0; each < 255; ++each) {
    tables.power[each] = tables.power[each + 255] = static_cast<std::uint8_t>(value);
    tables.logarithm[value] = static_cast<std::uint8_t>(each);
    value <<= 1U;
    value ^= value > 255 ? kPolynomial : 0;
  }
  return tables;
}
constexpr Tables kTables = makeTables();

constexpr std::uint8_t times(const std::uint8_t a, const std::uint8_t b) {
  return a == 0 || b == 0 ? std::uint8_t{0}
                          : kTables.power[std::size_t{kTables.logarithm[a]} + kTables.logarithm[b]];
}
constexpr std::uint8_t inverse(const std::uint8_t a) {
  return kTables.power[std::size_t{255} - kTables.logarithm[a]];
}

// No number is a row and a block, so there is always an inverse.
constexpr std::uint8_t factor(const std::uint8_t row, const std::size_t block) {
  static_assert(kMostRepairs + kMostBlocks <= 256);
  return inverse(static_cast<std::uint8_t>(row ^ (kMostRepairs + block)));
}
static_assert((kMostRepairs & (kMostRepairs - 1)) == 0);

void addTimes(const std::span<std::byte> to, const ByteView from, const std::uint8_t by) {
  std::array<std::byte, 256> product;
  for (std::size_t value = 0; value < product.size(); ++value) {
    product[value] = std::byte{times(static_cast<std::uint8_t>(value), by)};
  }
  for (std::size_t at = 0; at < from.size(); ++at) {
    to[at] ^= product[std::to_integer<std::size_t>(from[at])];
  }
}

ByteView blockOf(const ByteView group, const std::size_t block, const std::size_t span) {
  const auto start = std::min(block * span, group.size());
  return group.subspan(start, std::min(span, group.size() - start));
}

using Matrix = std::array<std::array<std::uint8_t, kMostRepairs>, kMostRepairs>;

// By Gauss and Jordan. Every part of a Cauchy matrix has an inverse.
Matrix invert(Matrix from, const std::size_t size) {
  Matrix to{};
  for (std::size_t each = 0; each < size; ++each) {
    to[each][each] = 1;
  }
  for (std::size_t column = 0; column < size; ++column) {
    auto pivot = column;
    while (from[pivot][column] == 0) {
      ++pivot;
    }
    std::swap(from[pivot], from[column]);
    std::swap(to[pivot], to[column]);
    const auto scale = inverse(from[column][column]);
    for (std::size_t each = 0; each < size; ++each) {
      from[column][each] = times(from[column][each], scale);
      to[column][each] = times(to[column][each], scale);
    }
    for (std::size_t row = 0; row < size; ++row) {
      const auto by = from[row][column];
      if (row == column || by == 0) {
        continue;
      }
      for (std::size_t each = 0; each < size; ++each) {
        from[row][each] ^= times(from[column][each], by);
        to[row][each] ^= times(to[column][each], by);
      }
    }
  }
  return to;
}

// The part of all spans in which the same blocks are missing.
struct Slice {
  std::size_t start{};
  std::size_t end{};
  std::vector<std::size_t> missing;
};

std::vector<Slice> slicesOf(const std::span<const Gap> gaps, const std::size_t span) {
  struct Missing {
    std::size_t block;
    std::size_t start;
    std::size_t end;
  };
  std::vector<Missing> missing;
  std::vector<std::size_t> edges;
  for (const auto& gap : gaps) {
    for (auto at = gap.start; at < gap.end;) {
      const auto block = at / span;
      const auto end = std::min(gap.end, (block + 1) * span);
      missing.push_back({block, at - block * span, end - block * span});
      edges.insert(edges.end(), {missing.back().start, missing.back().end});
      at = end;
    }
  }
  std::ranges::sort(edges);
  edges.erase(std::ranges::unique(edges).begin(), edges.end());
  std::vector<Slice> slices;
  for (std::size_t each = 0; each + 1 < edges.size(); ++each) {
    Slice slice{.start = edges[each], .end = edges[each + 1], .missing = {}};
    for (const auto& one : missing) {
      if (one.start <= slice.start && one.end >= slice.end) {
        slice.missing.push_back(one.block);
      }
    }
    if (!slice.missing.empty()) {
      slices.push_back(std::move(slice));
    }
  }
  return slices;
}

} // namespace

Repair makeRepair(const std::uint64_t offset, const ByteView group, const std::size_t span,
                  const std::uint8_t row) {
  Repair repair{.offset = offset, .size = group.size(), .row = row, .data = Bytes(span)};
  for (std::size_t block = 0; block * span < group.size(); ++block) {
    addTimes(repair.data, blockOf(group, block, span), factor(row, block));
  }
  return repair;
}

std::size_t repairsFor(const std::size_t blocks, const double loss) {
  // Below that, sending again now and then costs less than all the repairs.
  constexpr double kHardlyAny = 0.004;
  // Packets are often lost together, so a bit more than chance needs.
  constexpr double kTogether = 1.3;
  constexpr double kTooFew = 0.01; // Of all groups.
  if (loss < kHardlyAny) {
    return 0;
  }
  const double lost = std::min(loss * kTogether, 0.5);
  const auto most = std::min(blocks / 2 + 1, kMostRepairs);
  std::size_t repairs = 0;
  for (; repairs < most; ++repairs) {
    // The chance that more are lost than there are repairs.
    const auto all = static_cast<double>(blocks + repairs);
    double chance = std::pow(1 - lost, all);
    double enough = chance;
    for (std::size_t each = 1; each <= repairs; ++each) {
      chance *=
          (all - static_cast<double>(each) + 1) / static_cast<double>(each) * lost / (1 - lost);
      enough += chance;
    }
    if (1 - enough < kTooFew) {
      break;
    }
  }
  return repairs;
}

bool fill(const std::span<std::byte> group, const std::span<const Gap> gaps,
          const std::span<const Repair> repairs) {
  if (gaps.empty() || repairs.empty()) {
    return gaps.empty();
  }
  const auto span = repairs.front().data.size();
  const auto slices = slicesOf(gaps, span);
  if (std::ranges::any_of(slices,
                          [&](const auto& each) { return each.missing.size() > repairs.size(); })) {
    return false;
  }
  for (const auto& gap : gaps) {
    std::ranges::fill(group.subspan(gap.start, gap.end - gap.start), std::byte{0});
  }
  // What is left of each repair once everything that arrived is taken out.
  std::vector<Bytes> rest;
  const auto most = std::ranges::max(slices, {}, [](const auto& each) {
                      return each.missing.size();
                    }).missing.size();
  for (const auto& repair : repairs.first(most)) {
    rest.push_back(repair.data);
    for (std::size_t block = 0; block * span < group.size(); ++block) {
      addTimes(rest.back(), blockOf(group, block, span), factor(repair.row, block));
    }
  }
  for (const auto& [start, end, missing] : slices) {
    Matrix factors{};
    for (std::size_t row = 0; row < missing.size(); ++row) {
      for (std::size_t column = 0; column < missing.size(); ++column) {
        factors[row][column] = factor(repairs[row].row, missing[column]);
      }
    }
    const auto back = invert(factors, missing.size());
    for (std::size_t each = 0; each < missing.size(); ++each) {
      const auto to = group.subspan(missing[each] * span + start, end - start);
      for (std::size_t row = 0; row < missing.size(); ++row) {
        addTimes(to, ByteView{rest[row]}.subspan(start, end - start), back[each][row]);
      }
    }
  }
  return true;
}

} // namespace net
