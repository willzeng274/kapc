#include "stream.hpp"

#include <kapb/bytes.hpp>

#include <algorithm>

namespace net {
namespace {

using Length = std::uint32_t;

// What may wait for a missing piece: half a second at 500 Mbps, the most we send.
constexpr std::size_t kMostEarly = 32U << 20;

} // namespace

void SendStream::send(const ByteView message) {
  const auto at = bytes_.size();
  bytes_.resize(at + sizeof(Length));
  kapb::store(bytes_.data() + at, static_cast<Length>(message.size()));
  bytes_.insert(bytes_.end(), message.begin(), message.end());
}

SendStream::Piece SendStream::takePiece(const std::size_t most) {
  auto range = lost_.empty() ? Ranges::Range{next_, end()} : lost_.first();
  range.end = std::min(range.end, range.start + most);
  lost_.remove(range);
  next_ = std::max(next_, range.end);
  return {.offset = range.start,
          .bytes = ByteView{bytes_}.subspan(static_cast<std::size_t>(range.start - start_),
                                            static_cast<std::size_t>(range.end - range.start))};
}

void SendStream::arrived(const std::uint64_t offset, const std::size_t size) {
  arrived_.add({offset, offset + size});
  lost_.remove({offset, offset + size});
  if (arrived_.first().start > start_ + done_) {
    return;
  }
  done_ = static_cast<std::size_t>(arrived_.first().end - start_);
  // Moving the rest to the front only when most of it is done keeps the cost low.
  if (const auto gone = static_cast<std::size_t>(std::min(start_ + done_, keepFrom_) - start_);
      gone > bytes_.size() / 2) {
    bytes_.erase(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(gone));
    start_ += gone;
    done_ -= gone;
  }
}

void SendStream::lost(const std::uint64_t offset, const std::size_t size) {
  // Part of it may have arrived in another packet.
  Ranges missing;
  missing.add({offset, offset + size});
  auto arrived = arrived_;
  while (!arrived.empty()) {
    missing.remove(arrived.first());
    arrived.remove(arrived.first());
  }
  while (!missing.empty()) {
    lost_.add(missing.first());
    missing.remove(missing.first());
  }
}

void SendStream::repeat(const std::size_t most) {
  const auto from = start_ + done_;
  lost(from, static_cast<std::size_t>(std::min<std::uint64_t>(next_ - from, most)));
}

void ReceiveStream::append(const std::uint64_t offset, const ByteView bytes) {
  const auto known =
      static_cast<std::size_t>(std::min<std::uint64_t>(next_ - offset, bytes.size()));
  ready_.insert(ready_.end(), bytes.begin() + static_cast<std::ptrdiff_t>(known), bytes.end());
  next_ += bytes.size() - known;
}

bool ReceiveStream::receive(const std::uint64_t offset, const ByteView bytes) {
  if (offset > next_) {
    const auto [at, isNew] = early_.try_emplace(offset);
    if (isNew || at->second.size() < bytes.size()) {
      earlySize_ += bytes.size() - at->second.size();
      at->second.assign(bytes.begin(), bytes.end());
    }
  } else {
    append(offset, bytes);
    while (!early_.empty() && early_.begin()->first <= next_) {
      append(early_.begin()->first, early_.begin()->second);
      earlySize_ -= early_.begin()->second.size();
      early_.erase(early_.begin());
    }
  }
  if (!repairs_.empty()) {
    useRepairs();
  }
  return earlySize_ <= kMostEarly &&
         (ready_.size() < sizeof(Length) || kapb::load<Length>(ready_.data()) <= kLargestMessage);
}

bool ReceiveStream::receive(Repair repair) {
  const auto span = repair.data.size();
  if (span == 0 || repair.size == 0 || repair.size > kMostBlocks * span ||
      repair.row >= kMostRepairs) {
    return false;
  }
  if (repair.offset + repair.size <= next_) {
    return true; // Nothing of it was lost.
  }
  // Someone who sends nonsense could fill the memory otherwise.
  constexpr std::size_t kMostGroups = 64;
  if (repairs_.size() >= kMostGroups && !repairs_.contains(repair.offset)) {
    repairs_.erase(repairs_.begin()); // Then it has to come again.
  }
  auto& group = repairs_[repair.offset];
  if (!group.empty() && (group.front().size != repair.size || group.front().data.size() != span ||
                         std::ranges::find(group, repair.row, &Repair::row) != group.end())) {
    return false;
  }
  group.push_back(std::move(repair));
  useRepairs();
  return true;
}

void ReceiveStream::useRepairs() {
  for (auto at = repairs_.begin(); at != repairs_.end();) {
    const auto& [offset, repairs] = *at;
    const bool isDone = offset + repairs.front().size <= next_;
    if (!isDone && !use(repairs)) {
      ++at;
    } else if (isDone) {
      at = repairs_.erase(at);
    } else {
      return; // That called this again.
    }
  }
}

bool ReceiveStream::use(const std::vector<Repair>& repairs) {
  const auto offset = repairs.front().offset;
  const auto end = offset + repairs.front().size;
  const auto first = next_ - ready_.size();
  if (offset < first) {
    return false; // Not what the other side sends, because a group is always in one message.
  }
  Bytes group(repairs.front().size);
  std::vector<Gap> gaps;
  std::size_t known = 0; // Up to where nothing is missing, or it is one of the gaps.
  const auto add = [&](const std::uint64_t at, const ByteView bytes) {
    const auto from = std::max(at, offset);
    const auto to = std::min(at + bytes.size(), end);
    if (from >= to) {
      return;
    }
    const auto start = static_cast<std::size_t>(from - offset);
    if (start > known) {
      gaps.push_back({known, start});
    }
    std::ranges::copy(
        bytes.subspan(static_cast<std::size_t>(from - at), static_cast<std::size_t>(to - from)),
        group.begin() + static_cast<std::ptrdiff_t>(start));
    known = std::max(known, static_cast<std::size_t>(to - offset));
  };
  add(first, ready_);
  for (const auto& [at, bytes] : early_) {
    add(at, bytes);
  }
  if (known < group.size()) {
    gaps.push_back({known, group.size()});
  }
  if (!fill(group, gaps, repairs)) {
    return false;
  }
  repairs_.erase(offset);
  static_cast<void>(receive(offset, group));
  return true;
}

std::optional<Bytes> ReceiveStream::takeMessage() {
  if (ready_.size() < sizeof(Length)) {
    return std::nullopt;
  }
  const auto end = sizeof(Length) + std::size_t{kapb::load<Length>(ready_.data())};
  if (ready_.size() < end) {
    return std::nullopt;
  }
  const auto from = ready_.begin();
  Bytes message{from + sizeof(Length), from + static_cast<std::ptrdiff_t>(end)};
  ready_.erase(from, from + static_cast<std::ptrdiff_t>(end));
  return message;
}

} // namespace net
