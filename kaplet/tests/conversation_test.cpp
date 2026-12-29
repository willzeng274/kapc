#include <conversation.hpp>
#include <machine.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

using app::Stage;

namespace {

// A computer without windows, with a person at its terminal.
struct Terminal {
  Machine machine;
  std::vector<std::string> lines;
  kaplet::Conversation conversation{[this](const auto& task) { task(machine.node()); },
                                    [this](const std::string& line) { lines.push_back(line); }};

  Terminal(World& world, const std::string& name) : machine{world, name} {
    machine.onView = [this] { conversation.set(machine.view); };
    machine.onNotice = [this](const auto& notice) { conversation.on(notice); };
  }
  [[nodiscard]] bool shows(const std::string& text) const {
    return std::ranges::any_of(
        lines, [&](const auto& line) { return line.find(text) != std::string::npos; });
  }
};

struct Two {
  World world{1};
  Terminal server{world, "Server"};
  Machine laptop{world, "Laptop"};

  bool eventually(const std::function<bool()>& happened) {
    return world.runUntil(happened, std::chrono::minutes{2});
  }
  void meet() {
    laptop.node().pair(server.machine.address());
    REQUIRE(eventually([&] { return laptop.sees(server.machine).stage == Stage::typeCode; }));
  }
  void pair() {
    meet();
    REQUIRE(eventually([&] { return server.shows("Pair with it?"); }));
    laptop.node().enter(server.machine.key(), server.machine.sees(laptop).code);
    server.conversation.answer("y");
    REQUIRE(eventually([&] { return laptop.sees(server.machine).stage == Stage::connected; }));
  }
};

} // namespace

TEST_CASE("another computer pairs and is let in from the terminal") {
  Two two;
  two.pair();
  two.laptop.node().use(two.server.machine.key());
  REQUIRE(two.eventually([&] { return two.server.shows("Laptop wants to use this computer"); }));
  CHECK(!two.server.machine.controlled);
  two.server.conversation.answer("y");
  CHECK(two.eventually([&] { return two.server.machine.controlled; }));
  CHECK(two.eventually([&] { return two.server.shows("Laptop controls this computer."); }));
  CHECK(!two.server.machine.settings.known.front().withoutAsking);
}

TEST_CASE("always is remembered") {
  Two two;
  two.pair();
  two.laptop.node().use(two.server.machine.key());
  REQUIRE(two.eventually([&] { return two.server.shows("(y/n/always)"); }));
  two.server.conversation.answer("always");
  REQUIRE(two.eventually([&] { return two.server.machine.controlled; }));
  CHECK(two.server.machine.settings.known.front().withoutAsking);

  two.laptop.node().stopUsing(two.server.machine.key());
  REQUIRE(two.eventually([&] { return !two.server.machine.controlled; }));
  two.server.lines.clear();
  two.laptop.node().use(two.server.machine.key());
  CHECK(two.eventually([&] { return two.server.machine.controlled; }));
  CHECK(!two.server.shows("wants to use"));
}

TEST_CASE("anything but yes is a no") {
  Two two;
  two.pair();
  two.laptop.node().use(two.server.machine.key());
  REQUIRE(two.eventually([&] { return two.server.shows("wants to use this computer"); }));
  two.server.conversation.answer("");
  CHECK(two.eventually([&] { return two.laptop.wasTold(app::Notice::What::refused); }));
  CHECK(!two.server.machine.controlled);
}

TEST_CASE("nobody gets in while nobody is at the terminal") {
  Two two;
  two.pair();
  two.server.conversation.leave();
  two.laptop.node().use(two.server.machine.key());
  CHECK(two.eventually([&] { return two.laptop.wasTold(app::Notice::What::refused); }));
  CHECK(!two.server.machine.controlled);

  Machine stranger{two.world, "Stranger"};
  stranger.node().pair(two.server.machine.address());
  CHECK(two.eventually([&] { return stranger.wasTold(app::Notice::What::notPaired); }));
  CHECK(two.server.machine.settings.known.size() == 1);
}

TEST_CASE("the terminal can pair with a computer that shows the code") {
  Two two;
  two.server.machine.node().pair(two.laptop.address());
  REQUIRE(two.eventually([&] {
    return two.server.shows("Type the code that Laptop shows") &&
           two.laptop.sees(two.server.machine).stage == Stage::showCode;
  }));
  two.server.conversation.answer(two.laptop.sees(two.server.machine).code);
  two.laptop.node().approve(two.server.machine.key());
  CHECK(two.eventually([&] { return two.server.shows("Laptop is connected."); }));
}

TEST_CASE("a computer that was invited is asked for each thing when the other one wants it") {
  World world{1};
  Machine agent{world, "Agent"};
  Terminal server{world, "Server"};
  const auto eventually = [&](const std::function<bool()>& happened) {
    return world.runUntil(happened, std::chrono::minutes{2});
  };
  session::Invitation invitation;
  agent.node().invite({agent.address()}, std::chrono::minutes{1},
                      [&](const auto& made) { invitation = made; });
  server.machine.node().join(invitation);
  REQUIRE(eventually([&] { return server.shows("Agent is connected."); }));

  agent.node().use(server.machine.key());
  REQUIRE(eventually([&] { return server.shows("Agent wants to see this screen"); }));
  CHECK(server.machine.watching == 0);
  CHECK(!server.shows("mouse"));
  server.conversation.answer("y");
  REQUIRE(eventually([&] { return server.machine.watching == 1; }));

  REQUIRE(eventually([&] { return server.shows("wants to use the mouse and the keyboard"); }));
  server.conversation.answer("n");
  CHECK(!world.runUntil([&] { return server.machine.controlled; }, std::chrono::seconds{10}));
  CHECK(std::ranges::count_if(server.lines, [](const auto& line) {
          return line.find("mouse") != std::string::npos;
        }) == 1);
  const auto& may = server.machine.settings.known.front().may;
  CHECK(may == session::May{.screen = true, .mouse = false, .keys = false, .clipboard = false});

  // It may ask for the same once more in a new session.
  agent.node().stopUsing(server.machine.key());
  REQUIRE(eventually([&] { return server.machine.watching == 0; }));
  server.lines.clear();
  agent.node().use(server.machine.key());
  REQUIRE(eventually([&] { return server.shows("wants to use this computer"); }));
  server.conversation.answer("y");
  REQUIRE(eventually([&] { return server.shows("wants to use the mouse and the keyboard"); }));
  server.conversation.answer("y");
  CHECK(eventually([&] { return server.machine.controlled; }));
}
