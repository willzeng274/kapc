#include "network.hpp"
#include "repair.hpp"
#include "stream.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>
#include <vector>

using namespace std::chrono_literals;
using net::Bytes;

namespace {

Bytes noise(const std::size_t size, std::mt19937& random) {
  Bytes bytes(size);
  std::ranges::generate(bytes, [&] { return static_cast<std::byte>(random()); });
  return bytes;
}

// How old each picture is when it arrives, in order from the newest to the oldest.
std::vector<std::chrono::microseconds> agesOfPictures(const NetworkOptions& options) {
  constexpr std::chrono::microseconds kEvery{16'667};
  constexpr std::size_t kPicture = 5000;
  Network network{options};
  std::vector<net::Time> shown;
  std::vector<std::chrono::microseconds> ages;
  auto next = network.now();
  network.onStep = [&] {
    for (; next <= network.now(); next += kEvery) {
      shown.push_back(network.now());
      network.a().link.send(net::Stream::video, Bytes(kPicture));
    }
    while (ages.size() < network.b().events.size()) {
      ages.push_back(std::chrono::duration_cast<std::chrono::microseconds>(network.now() -
                                                                           shown[ages.size()]));
    }
  };
  network.run(20s);
  std::ranges::sort(ages);
  return ages;
}

} // namespace

TEST_CASE("as many repairs as there are lost pieces give all of them back") {
  std::mt19937 random{1};
  for (int round = 0; round < 500; ++round) {
    const std::size_t span = 1 + random() % 300;
    const auto group = noise(1 + random() % (net::kMostBlocks * span), random);
    // Pieces begin and end anywhere, but none is longer than a span.
    std::vector<net::Gap> pieces;
    for (std::size_t at = 0; at < group.size();) {
      const auto end = std::min(group.size(), at + 1 + random() % span);
      pieces.push_back({at, end});
      at = end;
    }
    std::ranges::shuffle(pieces, random);
    const auto lost = std::min<std::size_t>(1 + random() % net::kMostRepairs, pieces.size());
    std::vector<net::Gap> gaps{pieces.begin(), pieces.begin() + static_cast<std::ptrdiff_t>(lost)};
    std::vector<std::uint8_t> rows(net::kMostRepairs);
    std::ranges::generate(rows, [row = std::uint8_t{0}]() mutable { return row++; });
    std::ranges::shuffle(rows, random); // Any of them will do.
    std::vector<net::Repair> repairs;
    for (std::size_t each = 0; each < lost; ++each) {
      repairs.push_back(net::makeRepair(0, group, span, rows[each]));
    }
    auto damaged = group;
    for (const auto& [start, end] : gaps) {
      std::ranges::fill(std::span{damaged}.subspan(start, end - start), std::byte{0xEE});
    }
    std::ranges::sort(gaps, {}, &net::Gap::start);
    CAPTURE(round);
    REQUIRE(net::fill(damaged, gaps, repairs));
    REQUIRE(damaged == group);
  }
}

TEST_CASE("too few repairs change nothing") {
  std::mt19937 random{2};
  const auto group = noise(1000, random);
  auto damaged = group;
  const std::vector<net::Gap> gaps{{0, 100}, {300, 400}};
  const std::vector repairs{net::makeRepair(0, group, 100, 3)};
  CHECK(!net::fill(damaged, gaps, repairs));
  CHECK(damaged == group);
}

TEST_CASE("a network that loses nothing gets no repairs, and a worse one gets more") {
  for (std::size_t blocks = 1; blocks <= net::kMostBlocks; ++blocks) {
    CHECK(net::repairsFor(blocks, 0) == 0);
    std::size_t before = 0;
    for (const double loss : {0.01, 0.03, 0.08, 0.2, 0.9}) {
      const auto now = net::repairsFor(blocks, loss);
      CHECK(now >= std::max<std::size_t>(before, 1));
      CHECK(now <= net::kMostRepairs);
      before = now;
    }
  }
}

TEST_CASE("messages arrive in order from pieces and repairs, whichever of them do") {
  std::mt19937 random{3};
  constexpr std::size_t kSpan = 200;
  net::SendStream sending;
  net::ReceiveStream receiving;
  std::vector<Bytes> sent;
  std::vector<Bytes> received;
  int repaired = 0;
  for (int round = 0; round < 400; ++round) {
    sent.push_back(noise(1 + random() % 5000, random));
    const auto offset = sending.end();
    sending.keepFrom(offset);
    sending.send(sent.back());
    const auto size = static_cast<std::size_t>(sending.end() - offset);
    struct Part {
      net::Repair repair;
      bool isPiece{};
    };
    std::vector<Part> parts;
    while (sending.hasPiece()) {
      const auto piece = sending.takePiece(kSpan - random() % 50);
      parts.push_back(
          {{.offset = piece.offset, .data = {piece.bytes.begin(), piece.bytes.end()}}, true});
    }
    for (std::uint8_t row = 0; row < 3; ++row) {
      parts.push_back({net::makeRepair(offset, sending.bytes(offset, size), kSpan, row)});
    }
    std::ranges::shuffle(parts, random);
    const auto lost = random() % 5; // Two of them can be too many.
    for (std::size_t each = 0; each < parts.size(); ++each) {
      auto& [part, isPiece] = parts[each];
      if (each < lost) {
        if (isPiece) {
          sending.lost(part.offset, part.data.size());
        }
      } else if (isPiece) {
        REQUIRE(receiving.receive(part.offset, part.data));
        sending.arrived(part.offset, part.data.size());
      } else {
        REQUIRE(receiving.receive(std::move(part)));
      }
    }
    if (auto message = receiving.takeMessage()) {
      repaired += sending.hasPiece() ? 1 : 0;
      received.push_back(std::move(*message));
    }
    while (sending.hasPiece()) { // The usual way still works.
      const auto piece = sending.takePiece(kSpan);
      REQUIRE(receiving.receive(piece.offset, piece.bytes));
      sending.arrived(piece.offset, piece.bytes.size());
    }
    while (auto message = receiving.takeMessage()) {
      received.push_back(std::move(*message));
    }
  }
  CHECK(received == sent);
  CHECK(repaired > 100);
}

TEST_CASE("repairs that no honest computer sends are refused") {
  net::ReceiveStream receiving;
  CHECK(!receiving.receive(net::Repair{.offset = 0, .size = 10, .row = 0, .data = {}}));
  CHECK(!receiving.receive(net::Repair{.offset = 0, .size = 0, .row = 0, .data = Bytes(10)}));
  CHECK(
      !receiving.receive(net::Repair{.offset = 0, .size = 1'000'000, .row = 0, .data = Bytes(10)}));
  CHECK(!receiving.receive(net::Repair{.offset = 0, .size = 10, .row = 200, .data = Bytes(10)}));
  CHECK(receiving.receive(net::Repair{.offset = 0, .size = 100, .row = 0, .data = Bytes(10)}));
  CHECK(!receiving.receive(net::Repair{.offset = 0, .size = 90, .row = 1, .data = Bytes(10)}));
}

TEST_CASE("video does not wait for what was lost on poor Wi-Fi") {
  const auto ages =
      agesOfPictures({.delay = 30ms, .jitter = 10ms, .loss = 0.03, .bytesPerSecond = 10e6 / 8});
  REQUIRE(ages.size() > 1000);
  // The way there takes 30 to 40 ms. Asking for it again would take 60 more.
  CHECK(ages[ages.size() / 2] < 55ms);
  CHECK(ages[ages.size() * 95 / 100] < 90ms);
}
