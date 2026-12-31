#include "network.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <string>
#include <variant>
#include <vector>

using namespace std::chrono_literals;
using net::Bytes;
using net::Stream;

namespace {

Bytes message(const std::size_t size, const std::size_t value) {
  return Bytes(size, static_cast<std::byte>(value % 256));
}

std::vector<Bytes> messages(const Network::Side& side, const Stream stream) {
  std::vector<Bytes> result;
  for (const auto& event : side.events) {
    if (const auto* received = std::get_if<net::MessageReceived>(&event);
        received != nullptr && received->stream == stream) {
      result.push_back(received->message);
    }
  }
  return result;
}

template <typename Kind> std::size_t count(const Network::Side& side) {
  return static_cast<std::size_t>(std::ranges::count_if(
      side.events, [](const auto& event) { return std::holds_alternative<Kind>(event); }));
}

} // namespace

TEST_CASE("messages arrive complete and in order on any network") {
  struct Case {
    const char* name;
    NetworkOptions options;
  };
  const Case cases[]{
      {"perfect", {}},
      {"losing one in five", {.loss = 0.2}},
      {"mixing up the order", {.jitter = 30ms}},
      {"sending copies", {.copies = 0.5}},
      {"slow, with a short queue", {.bytesPerSecond = 2e6 / 8, .longestQueue = 50ms}},
      {"far away and bad", {.delay = 150ms, .jitter = 50ms, .loss = 0.1, .copies = 0.1}},
  };
  for (const auto& test : cases) {
    CAPTURE(test.name);
    Network network{test.options};
    std::vector<Bytes> sent;
    for (std::size_t at = 0; at < 100; ++at) {
      sent.push_back(message(at * 37 % 4000, at));
      network.a().link.send(Stream::control, sent.back());
      network.b().link.send(Stream::bulk, sent.back());
    }
    CHECK(network.runUntil(
        [&] {
          return messages(network.b(), Stream::control).size() == sent.size() &&
                 messages(network.a(), Stream::bulk).size() == sent.size();
        },
        60s));
    CHECK(messages(network.b(), Stream::control) == sent);
    CHECK(messages(network.a(), Stream::bulk) == sent);
    CHECK(!network.a().link.isClosed());
  }
}

TEST_CASE("input does not wait for a large transfer") {
  Network network{{.delay = 5ms, .bytesPerSecond = 20e6 / 8}};
  for (int part = 0; part < 50; ++part) {
    network.a().link.send(Stream::bulk, message(500'000, 1));
  }
  network.run(3s);
  REQUIRE(network.a().link.unsent(Stream::bulk) > 1'000'000);
  network.a().link.send(Stream::input, message(20, 2));
  CHECK(network.runUntil([&] { return !messages(network.b(), Stream::input).empty(); }, 25ms));
}

TEST_CASE("datagrams arrive once or not at all, and before video") {
  Network network{{.delay = 5ms, .jitter = 5ms, .loss = 0.1, .copies = 0.1, .bytesPerSecond = 5e6}};
  network.a().link.send(Stream::video, message(1'000'000, 1));
  constexpr std::size_t kDatagrams = 1000;
  for (std::size_t at = 0; at < kDatagrams; ++at) {
    network.a().link.sendDatagram(message(200, at));
  }
  REQUIRE(network.runUntil([&] { return !messages(network.b(), Stream::video).empty(); }, 10s));
  const auto received = count<net::DatagramReceived>(network.b());
  CHECK(received < kDatagrams);
  CHECK(received > kDatagrams * 8 / 10);
}

TEST_CASE("a single lost message is repeated soon") {
  Network network{{.delay = 10ms}};
  network.a().link.send(Stream::control, message(10, 1));
  network.run(100ms);
  network.options().loss = 1;
  network.a().link.send(Stream::control, message(10, 2));
  network.run(1ms);
  network.options().loss = 0;
  // Nothing follows it, so only a timer can notice.
  CHECK(
      network.runUntil([&] { return messages(network.b(), Stream::control).size() == 2; }, 100ms));
}

TEST_CASE("everything goes on soon after a network that carried nothing") {
  // How soon depends on when it ends, so on the worst of several.
  auto longest = 0us;
  for (auto gone = 1000ms; gone <= 2000ms; gone += 100ms) {
    Network network{{.delay = 10ms}};
    auto& a = network.a().link;
    auto& arrived = network.b().events;
    const auto send = [&] { a.send(net::Stream::video, net::Bytes(5000)); };
    network.onStep = [&] {
      if (a.unsent(net::Stream::video) == 0) {
        send();
      }
    };
    network.run(1s);
    network.options().loss = 1;
    network.run(gone);
    network.options().loss = 0;
    arrived.clear();
    const auto before = network.now();
    REQUIRE(network.runUntil([&] { return !arrived.empty(); }, 5s));
    longest = std::max(
        longest, std::chrono::duration_cast<std::chrono::microseconds>(network.now() - before));
  }
  CHECK(longest < 300ms);
}

TEST_CASE("an idle link stays open and costs almost nothing") {
  Network network{{}};
  network.run(1s);
  const auto before = network.a().bytesSent;
  network.run(60s);
  CHECK(!network.a().link.isClosed());
  CHECK(!network.b().link.isClosed());
  CHECK(network.a().bytesSent - before < 2'000);
}

TEST_CASE("a link closes when the other side leaves or disappears") {
  Network network{{}};
  SUBCASE("leaves") {
    network.a().link.close();
    network.run(100ms);
    CHECK(network.b().link.isClosed());
  }
  SUBCASE("disappears") {
    network.options().loss = 1;
    network.run(10s);
    CHECK(!network.b().link.isClosed());
    network.run(10s);
    CHECK(network.b().link.isClosed());
  }
}

TEST_CASE("packets from someone else and old copies are ignored") {
  Network network{{}};
  network.a().link.send(Stream::control, message(10, 1));
  auto packet = network.a().link.takePacket(network.now());
  REQUIRE(packet);
  auto changed = *packet;
  changed.back() ^= std::byte{1};
  CHECK(!network.b().link.receive(changed, network.now()));
  CHECK(!network.b().link.receive(message(100, 7), network.now()));
  CHECK(!network.b().link.receive({}, network.now()));
  CHECK(network.b().link.receive(*packet, network.now()));
  CHECK(!network.b().link.receive(*packet, network.now()));
  CHECK(!network.b().link.isClosed());
}

TEST_CASE("packets never go over the size every network carries") {
  Network network{{.loss = 0.05}};
  for (std::size_t id = 0; id < 200; ++id) {
    network.a().link.sendDatagram(message(net::Link::largestDatagram(), id));
    network.a().link.send(Stream::input, message(id, id));
    network.b().link.send(Stream::bulk, message(3000, id));
  }
  network.run(2s);
  CHECK(network.a().largestPacket == net::kLargestPacket - net::kAddressing);
  CHECK(network.b().largestPacket <= net::kLargestPacket);
}
