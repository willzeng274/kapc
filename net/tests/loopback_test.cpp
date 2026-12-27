#include <net/loopback.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <deque>
#include <optional>
#include <random>
#include <thread>

using namespace std::chrono_literals;
using net::Loopback;
using What = Loopback::Event::What;

namespace {

std::uint16_t anyPort() {
  return static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
}

// One with what it told so far.
struct Side {
  Loopback loopback{[] {}};
  std::deque<Loopback::Event> events;

  // Nothing if it does not happen within some time.
  std::optional<Loopback::Event> next(const What what) {
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < end) {
      for (auto& event : loopback.takeEvents()) {
        events.push_back(std::move(event));
      }
      while (!events.empty()) {
        auto event = std::move(events.front());
        events.pop_front();
        if (event.what == what) {
          return event;
        }
      }
      std::this_thread::sleep_for(1ms);
    }
    return std::nullopt;
  }
};

net::Bytes bytes(const std::size_t size) {
  net::Bytes result(size);
  for (std::size_t at = 0; at < size; ++at) {
    result[at] = static_cast<std::byte>(at * 7);
  }
  return result;
}

} // namespace

TEST_CASE("two programs talk through a port, and each ends when it wants") {
  Side server;
  Side client;
  const auto port = anyPort();
  REQUIRE(server.loopback.listen(port));
  constexpr Loopback::Id kOurs = 9;
  client.loopback.connect(kOurs, port);
  const auto came = server.next(What::came);
  REQUIRE(came);
  CHECK(came->port == port);

  const auto all = bytes(300'000);
  client.loopback.write(kOurs, all);
  client.loopback.end(kOurs);
  net::Bytes got;
  std::size_t allowed = 0;
  while (got.size() < all.size()) {
    server.loopback.mayRead(came->id, 10'000);
    allowed += 10'000;
    const auto part = server.next(What::arrived);
    REQUIRE(part);
    got.insert(got.end(), part->data.begin(), part->data.end());
    CHECK(got.size() <= allowed);
  }
  CHECK(got == all);
  server.loopback.mayRead(came->id, 1);
  CHECK(server.next(What::ended));
  // The other direction still works.
  server.loopback.write(came->id, bytes(10));
  server.loopback.end(came->id);
  client.loopback.mayRead(kOurs, 100);
  const auto answer = client.next(What::arrived);
  REQUIRE(answer);
  CHECK(answer->data == bytes(10));
  CHECK(client.next(What::gone));
}

TEST_CASE("nothing is read before it may, and a port belongs to one program") {
  Side server;
  Side client;
  const auto port = anyPort();
  REQUIRE(server.loopback.listen(port));
  Loopback other{[] {}};
  CHECK(!other.listen(port));
  client.loopback.connect(1, port);
  const auto came = server.next(What::came);
  REQUIRE(came);
  client.loopback.write(1, bytes(10));
  std::this_thread::sleep_for(50ms);
  CHECK(server.loopback.takeEvents().empty());

  server.loopback.stopListening(port);
  std::this_thread::sleep_for(50ms);
  CHECK(other.listen(port));
}

TEST_CASE("a port that nobody listens to is noticed") {
  Side client;
  client.loopback.connect(1, anyPort());
  CHECK(client.next(What::gone));
}
