#pragma once

#include "ranges.hpp"
#include "repair.hpp"

#include <net/crypto.hpp>

#include <cstdint>
#include <map>
#include <optional>

namespace net {

// Messages that arrive complete and in order, as one long run of bytes. Each
// message has its length in front.

// Enough for a whole 8K picture at the best quality, and for a large clipboard
// text. Files are sent in parts.
inline constexpr std::size_t kLargestMessage = std::size_t{8} << 20;

class SendStream {
public:
  struct Piece {
    std::uint64_t offset{};
    ByteView bytes;
  };

  void send(ByteView message);

  [[nodiscard]] bool hasPiece() const { return !lost_.empty() || next_ < end(); }
  // The next piece to put in a packet, lost ones first. Only valid until the
  // stream is used again.
  [[nodiscard]] Piece takePiece(std::size_t most);

  void arrived(std::uint64_t offset, std::size_t size);
  void lost(std::uint64_t offset, std::size_t size);
  // Gives the oldest that did not arrive yet once more, together with what is new. At
  // most so many bytes.
  void repeat(std::size_t most);

  // Where the next message will begin, and up to where everything was sent once.
  [[nodiscard]] std::uint64_t end() const { return start_ + bytes_.size(); }
  [[nodiscard]] std::uint64_t sent() const { return next_; }
  // Keeps everything from there on, also what arrived.
  void keepFrom(std::uint64_t offset) { keepFrom_ = offset; }
  [[nodiscard]] ByteView bytes(std::uint64_t offset, std::size_t size) const {
    return ByteView{bytes_}.subspan(static_cast<std::size_t>(offset - start_), size);
  }

  // What takePiece still has to give.
  [[nodiscard]] std::size_t unsent() const {
    return static_cast<std::size_t>(end() - next_ + lost_.total());
  }

private:
  Bytes bytes_;
  std::size_t done_{};    // At the front of bytes_, no longer needed.
  std::uint64_t start_{}; // The offset of the first of bytes_.
  std::uint64_t next_{};  // The first offset that was never sent.
  std::uint64_t keepFrom_{~std::uint64_t{0}};
  Ranges arrived_;
  Ranges lost_;
};

class ReceiveStream {
public:
  // False when the other side breaks the rules.
  [[nodiscard]] bool receive(std::uint64_t offset, ByteView bytes);
  // The same.
  [[nodiscard]] bool receive(Repair repair);
  [[nodiscard]] std::optional<Bytes> takeMessage();

private:
  void append(std::uint64_t offset, ByteView bytes);
  void useRepairs();
  // False if there are not enough yet.
  bool use(const std::vector<Repair>& repairs);

  Bytes ready_;
  std::uint64_t next_{};
  std::map<std::uint64_t, Bytes> early_;
  std::size_t earlySize_{};
  std::map<std::uint64_t, std::vector<Repair>> repairs_; // By the offset of their group.
};

} // namespace net
