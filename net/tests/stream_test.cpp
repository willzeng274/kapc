#include "ranges.hpp"
#include "stream.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <deque>
#include <random>
#include <set>
#include <vector>

using net::Bytes;
using net::Ranges;

namespace {

Bytes message(const std::size_t size, const int value) {
  return Bytes(size, static_cast<std::byte>(value));
}

} // namespace

TEST_CASE("ranges behave like a set of numbers") {
  std::mt19937 random{1};
  constexpr std::uint64_t kNumbers = 40;
  Ranges ranges;
  std::set<std::uint64_t> expected;
  for (int round = 0; round < 5000; ++round) {
    const std::uint64_t start = random() % kNumbers;
    const std::uint64_t end = start + random() % 10;
    const bool adding = random() % 2 == 0;
    for (auto number = start; number < end; ++number) {
      adding ? static_cast<void>(expected.insert(number))
             : static_cast<void>(expected.erase(number));
    }
    adding ? ranges.add({start, end}) : ranges.remove({start, end});

    std::set<std::uint64_t> actual;
    for (auto left = ranges; !left.empty(); left.remove(left.first())) {
      for (auto number = left.first().start; number < left.first().end; ++number) {
        actual.insert(number);
      }
    }
    REQUIRE(actual == expected);
    REQUIRE(ranges.total() == expected.size());
  }
}

TEST_CASE("messages arrive once and in order, whatever happens to the pieces") {
  std::mt19937 random{2};
  net::SendStream sending;
  net::ReceiveStream receiving;
  std::vector<Bytes> sent;
  std::vector<Bytes> received;

  struct Piece {
    std::uint64_t offset;
    Bytes bytes;
  };
  std::deque<Piece> onTheWay;
  constexpr std::size_t kMessages = 300;
  while (received.size() < kMessages) {
    if (sent.size() < kMessages && random() % 3 == 0) {
      sent.push_back(message(random() % 5000, static_cast<int>(sent.size() % 256)));
      sending.send(sent.back());
    }
    if (sending.hasPiece()) {
      const auto piece = sending.takePiece(1 + random() % 1000);
      onTheWay.push_back({piece.offset, {piece.bytes.begin(), piece.bytes.end()}});
    }
    if (onTheWay.empty()) {
      continue;
    }
    // Any piece may be next. It is lost, arrives, or arrives without the sender
    // finding out.
    std::swap(onTheWay[random() % onTheWay.size()], onTheWay.front());
    const auto piece = std::move(onTheWay.front());
    onTheWay.pop_front();
    const auto fate = random() % 4;
    if (fate != 0) {
      REQUIRE(receiving.receive(piece.offset, piece.bytes));
    }
    if (fate >= 2) {
      sending.arrived(piece.offset, piece.bytes.size());
    } else {
      sending.lost(piece.offset, piece.bytes.size());
    }
    while (auto next = receiving.takeMessage()) {
      received.push_back(std::move(*next));
    }
  }
  CHECK(received == sent);
}

TEST_CASE("what is left to send counts what was lost") {
  net::SendStream sending;
  sending.send(message(100, 1));
  const auto all = sending.unsent();
  static_cast<void>(sending.takePiece(30));
  CHECK(sending.unsent() == all - 30);
  static_cast<void>(sending.takePiece(1000));
  CHECK(sending.unsent() == 0);
  sending.lost(0, 30);
  CHECK(sending.unsent() == 30);
  // It did arrive after all, so there is nothing to repeat.
  sending.arrived(0, all);
  CHECK(sending.unsent() == 0);
  sending.lost(0, 30);
  CHECK(!sending.hasPiece());
}

TEST_CASE("a message that is too large is refused before it arrives") {
  net::ReceiveStream receiving;
  Bytes length(4);
  length[3] = std::byte{1}; // 16 MiB
  CHECK(!receiving.receive(0, length));
}
