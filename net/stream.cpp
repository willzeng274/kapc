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
  if (done_ > bytes_.size() / 2) {
    bytes_.erase(bytes_.begin(), bytes_.begin() + static_cast<std::ptrdiff_t>(done_));
    start_ += done_;
    done_ = 0;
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

bool ReceiveStream::receive(const std::uint64_t offset, ByteView bytes) {
  if (offset > next_) {
    const auto [at, isNew] = early_.try_emplace(offset);
    if (isNew || at->second.size() < bytes.size()) {
      earlySize_ += bytes.size() - at->second.size();
      at->second.assign(bytes.begin(), bytes.end());
    }
    return earlySize_ <= kMostEarly;
  }
  const auto append = [&](const std::uint64_t start, const ByteView piece) {
    const auto known =
        static_cast<std::size_t>(std::min<std::uint64_t>(next_ - start, piece.size()));
    ready_.insert(ready_.end(), piece.begin() + static_cast<std::ptrdiff_t>(known), piece.end());
    next_ += piece.size() - known;
  };
  append(offset, bytes);
  while (!early_.empty() && early_.begin()->first <= next_) {
    append(early_.begin()->first, early_.begin()->second);
    earlySize_ -= early_.begin()->second.size();
    early_.erase(early_.begin());
  }
  return ready_.size() < sizeof(Length) || kapb::load<Length>(ready_.data()) <= kLargestMessage;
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
