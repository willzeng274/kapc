#include "connected.hpp"

#include <session/ports.hpp>

#include <session.hpp>

#include <random>

#ifndef _WIN32
#include <sys/resource.h>
#endif

using namespace std::chrono_literals;
using What = net::Loopback::Event::What;
using State = session::PortGuest::State;

namespace {

// Side a lets programs at side b reach one of its ports.
struct Ports {
  std::uint16_t target{static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000)};
  std::uint16_t there{static_cast<std::uint16_t>(target + 1)};
  net::Loopback program{[] {}};
  net::Loopback browser{[] {}};
  Connected both;
  session::PortGuest guest{[] {}};
  session::PortHost host{[] {}};
  std::size_t open{}; // At the program.

  Ports() {
#ifndef _WIN32
    rlimit most{};
    getrlimit(RLIMIT_NOFILE, &most);
    most.rlim_cur = std::max<rlim_t>(most.rlim_cur, std::min<rlim_t>(most.rlim_max, 4096));
    setrlimit(RLIMIT_NOFILE, &most);
#endif
    REQUIRE(program.listen(target));
    both.a.onMessage = [this](const auto& received) {
      CHECK(guest.on(received.message, both.a.link()).isOurs);
    };
    both.b.onMessage = [this](const auto& received) {
      CHECK(host.on(received.message, net::Clock::now()));
    };
    both.a.update = [this](const net::Time) {
      guest.update(both.a.link());
      for (const auto& event : program.takeEvents()) {
        if (event.what == What::came) {
          ++open;
          program.mayRead(event.id, 1);
        } else if (event.what == What::ended || event.what == What::gone) {
          --open;
          program.drop(event.id);
        }
      }
      return net::Time::max();
    };
    both.b.update = [this](const net::Time now) { return host.update(both.b.link(), now); };
    host.allow({there});
    ask();
  }
  void ask() {
    guest.open(there, {.target = target, .what = "a test", .idle = 60s}, &both.a.link());
    REQUIRE(both.runUntil([&] { return state() == State::open; }));
  }
  [[nodiscard]] State state() const { return guest.ports().at(there).state; }
};

} // namespace

TEST_CASE("a port still works after too many wanted it at once") {
  Ports test;
  constexpr net::Loopback::Id kMany = 300;
  constexpr std::size_t kMost = 128;
  for (net::Loopback::Id id = 1; id <= kMany; ++id) {
    test.browser.connect(id, test.there);
  }
  REQUIRE(test.both.runUntil([&] { return test.open == kMost; }));
  test.both.runFor(200ms);
  CHECK(test.open == kMost);
  for (net::Loopback::Id id = 1; id <= kMany; ++id) {
    test.browser.drop(id);
  }
  CHECK(test.both.runUntil([&] { return test.open == 0; }));
  test.browser.connect(kMany + 1, test.there);
  CHECK(test.both.runUntil([&] { return test.open == 1; }));
}

TEST_CASE("programs hear that a port was taken back") {
  Ports test;
  test.browser.connect(1, test.there);
  REQUIRE(test.both.runUntil([&] { return test.open == 1; }));
  test.host.allow({});
  CHECK(test.both.runUntil([&] { return test.open == 0; }));
  CHECK(test.state() == State::refused);

  // Whatever the other computer says then, it does not get there.
  net::Bytes message;
  REQUIRE(kapb::encode(session::PortConnect{.id = 99, .port = test.there}, message));
  CHECK(test.guest.on(message, test.both.a.link()).isOurs);
  test.both.runFor(200ms);
  CHECK(test.open == 0);
}
