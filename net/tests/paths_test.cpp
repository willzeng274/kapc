#include "world.hpp"

#include <net/endpoint.hpp>
#include <net/relay_wire.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <vector>

using namespace std::chrono_literals;

namespace {

// A computer in a home, that tells the other one where it is, as a node does.
struct Computer {
  Computer(World& in, const std::size_t home) : world{in}, host{in.add()} {
    world.moveIn(host, home);
    endpoint = std::make_unique<net::Endpoint>(world.plug(host), net::makeKeyPair());
    world.start(host, [this] { run(); });
  }

  void run() {
    endpoint->setOutside(net::Wire::Outside::look);
    const auto event = endpoint->run(world.now() + 100ms);
    if (!event) {
      return;
    }
    if (const auto* const connected = std::get_if<net::Connected>(&*event)) {
      id = connected->id;
      at = connected->address;
    } else if (const auto* const moved = std::get_if<net::Moved>(&*event)) {
      at = moved->address;
      ++moves;
    } else if (std::holds_alternative<net::Closed>(*event)) {
      isClosed = true;
    } else if (const auto* const received = std::get_if<net::Received>(&*event)) {
      ++arrived;
      lastAt = world.now();
      static_cast<void>(received);
    }
  }
  void say(const std::size_t size = 100) const {
    if (auto* const link = endpoint->link(id)) {
      link->send(net::Stream::video, net::Bytes(size));
    }
  }
  [[nodiscard]] bool isDirect() const { return at && !net::isAtRelay(*at); }

  World& world;
  World::Host host;
  std::unique_ptr<net::Endpoint> endpoint;
  net::LinkId id{};
  std::optional<net::Address> at;
  int moves{};
  int arrived{};
  net::Time lastAt{};
  bool isClosed{};
};

struct Two {
  explicit Two(const World::Router& one = {}, const World::Router& other = {}) {
    world.setRouter(1, one);
    world.setRouter(2, other);
  }
  void connect() {
    static_cast<void>(laptop.endpoint->call(world.relayAddress(agent.host)));
    REQUIRE(world.runUntil([&] { return laptop.at && agent.at; }, 5s));
    REQUIRE(!laptop.isDirect());
  }
  void swap() {
    agent.endpoint->offer(agent.id, laptop.endpoint->outside());
    // The other one hears of it a little later.
    world.run(150ms);
    laptop.endpoint->offer(laptop.id, agent.endpoint->outside());
  }
  [[nodiscard]] bool areDirect() const { return laptop.isDirect() && agent.isDirect(); }
  // Both send all the time. Returns the longest time in which nothing arrived.
  std::chrono::milliseconds talk(const std::chrono::milliseconds time) {
    auto longest = 0ms;
    const auto end = world.now() + time;
    laptop.lastAt = agent.lastAt = world.now();
    while (world.now() < end) {
      laptop.say();
      agent.say();
      world.run(20ms);
      for (const auto* const each : {&laptop, &agent}) {
        longest = std::max(longest, std::chrono::duration_cast<std::chrono::milliseconds>(
                                        world.now() - each->lastAt));
      }
    }
    return longest;
  }

  World world{7};
  Computer laptop{world, 1};
  Computer agent{world, 2};
};

constexpr World::Router kChanges{.changesPorts = true};

} // namespace

TEST_CASE("two computers behind routers find a direct way, without a break") {
  Two two;
  two.connect();
  two.swap();
  CHECK(two.talk(3s) < 300ms);
  CHECK(two.areDirect());
  CHECK(two.laptop.moves == 1); // Once it has a good one it stays.
  two.talk(20s);
  CHECK(two.laptop.moves == 1);
}

TEST_CASE("which routers let a direct way through") {
  bool isPossible = true;
  std::optional<Two> two;
  SUBCASE("one gives a new port for each destination, and the other opens one") {
    two.emplace(kChanges, World::Router{.opens = true});
  }
  SUBCASE("both do") {
    two.emplace(kChanges, kChanges);
    isPossible = false;
  }
  SUBCASE("one lets no UDP through") {
    two.emplace(World::Router{.lets = false}, World::Router{});
    isPossible = false;
  }
  two->connect();
  two->swap();
  // Where it is not possible, everything goes on through the relay.
  CHECK(two->talk(10s) < 500ms);
  CHECK(two->areDirect() == isPossible);
  CHECK(!two->laptop.isClosed);
}

TEST_CASE("computers in the same home use their own network") {
  World world{3};
  Computer laptop{world, 1};
  Computer agent{world, 1};
  static_cast<void>(laptop.endpoint->call(world.relayAddress(agent.host)));
  REQUIRE(world.runUntil([&] { return laptop.at && agent.at; }, 5s));
  laptop.endpoint->offer(laptop.id, agent.endpoint->outside());
  agent.endpoint->offer(agent.id, laptop.endpoint->outside());
  world.run(3s);
  CHECK((laptop.at == world.address(agent.host)));
}

TEST_CASE("the relay takes over when the direct way ends, and gives it back") {
  Two two;
  two.connect();
  two.swap();
  two.talk(3s);
  REQUIRE(two.areDirect());
  two.world.setRouter(1, {.lets = false});
  // Nobody should have to wait longer than this.
  CHECK(two.talk(5s) < 3s);
  CHECK(!two.laptop.isDirect());
  CHECK(!two.laptop.isClosed);
  two.world.setRouter(1, {});
  two.swap();
  two.talk(5s);
  CHECK(two.areDirect());
}

TEST_CASE("a direct way stays open while nobody says anything") {
  Two two;
  two.connect();
  two.swap();
  two.talk(3s);
  REQUIRE(two.areDirect());
  const auto moves = two.laptop.moves;
  two.world.run(10min);
  CHECK(two.areDirect());
  CHECK(two.laptop.moves == moves);
  CHECK(!two.laptop.isClosed);
}

TEST_CASE("addresses that nobody has do no harm") {
  Two two;
  two.connect();
  std::vector<net::Address> wrong;
  for (std::uint16_t port = 1; port <= 40; ++port) {
    auto address = two.world.address(two.agent.host);
    address.port = port;
    address.ip[14] = std::byte{9};
    wrong.push_back(address);
  }
  two.laptop.endpoint->offer(two.laptop.id, wrong);
  CHECK(two.talk(5s) < 500ms);
  CHECK(!two.laptop.isDirect());
  two.swap();
  two.talk(5s);
  CHECK(two.areDirect());
}
