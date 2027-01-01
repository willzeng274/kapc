#include "paths.hpp"
#include "world.hpp"

#include <net/endpoint.hpp>
#include <net/relay_wire.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <random>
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
      if (const auto* const message = std::get_if<net::MessageReceived>(&received->event)) {
        bytes += message->message.size();
      }
      lastAt = world.now();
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
  std::size_t bytes{};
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

TEST_CASE("video goes on as fast when the way changes") {
  // The relay takes longer. That is no queue, so nobody has to slow down for it.
  Two two;
  two.connect();
  two.swap();
  two.talk(3s);
  REQUIRE(two.areDirect());
  const auto stream = [&](const std::chrono::milliseconds time) {
    constexpr auto kFrameTime = 20ms;
    const auto before = two.agent.bytes;
    for (const auto end = two.world.now() + time; two.world.now() < end;
         two.world.run(kFrameTime)) {
      const auto& link = *two.laptop.endpoint->link(two.laptop.id);
      const double most = std::min(link.statistics().bytesPerSecond, 2e6);
      two.agent.say(); // As someone who types.
      if (link.unsent(net::Stream::video) == 0) {
        two.laptop.say(
            static_cast<std::size_t>(most * std::chrono::duration<double>{kFrameTime}.count()));
      }
    }
    return static_cast<double>(two.agent.bytes - before) /
           std::chrono::duration<double>{time}.count();
  };
  stream(5s);
  const auto direct = stream(5s);
  two.world.setRouter(1, {.lets = false});
  stream(3s); // To find out, and to begin again.
  REQUIRE(!two.laptop.isDirect());
  CHECK(stream(5s) > direct * 0.4); // It was a sixtieth.
}

// Two addresses of one computer on the same Wi-Fi, which answers quickly or slowly by chance.
TEST_CASE("equal ways do not change places because one answer was late") {
  const auto first = net::toAddress("192.168.1.2:7000");
  const auto second = net::toAddress("192.168.1.3:7000");
  auto now = net::Time{} + 1h;
  net::Paths paths{*first, true, now};
  paths.offer({*first, *second}, now);

  struct Answer {
    net::Time at;
    net::Address from;
    std::uint64_t number;
  };
  std::vector<Answer> answers;
  std::mt19937 random{1};
  std::exponential_distribution<double> late{1.0 / 30}; // Milliseconds, as measured on a Mac.
  int changes = 0;
  auto before = paths.current();
  for (const auto end = now + 1h; now < end; now += 1ms) {
    static_cast<void>(
        paths.update(false, now, [&](const net::Address& to, const std::uint64_t number) {
          const auto wait = std::chrono::milliseconds{5 + static_cast<int>(late(random))};
          answers.push_back({now + wait, to, number});
        }));
    std::erase_if(answers, [&](const auto& each) {
      if (each.at > now) {
        return false;
      }
      paths.arrived(each.from, {.answer = each.number}, now);
      return true;
    });
    changes += paths.current() == before ? 0 : 1;
    before = paths.current();
  }
  CHECK(changes <= 4); // It was 89 when the last answer alone counted.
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
