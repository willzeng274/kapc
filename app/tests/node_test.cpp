#include "machine.hpp"

#include <doctest/doctest.h>

using namespace std::chrono_literals;
using app::Computer;
using app::Notice;
using app::Settings;
using app::Stage;
using session::Access;

namespace {

struct Two {
  World world{1};
  Machine desk{world, "Desk"};
  Machine laptop{world, "Laptop"};

  bool eventually(const std::function<bool()>& happened) {
    return world.runUntil(happened, std::chrono::minutes{2});
  }
  [[nodiscard]] bool areConnected() const {
    return desk.sees(laptop).stage == Stage::connected &&
           laptop.sees(desk).stage == Stage::connected;
  }
  void pair() {
    laptop.node().pair(desk.address());
    REQUIRE(eventually([&] {
      return desk.sees(laptop).stage == Stage::showCode &&
             laptop.sees(desk).stage == Stage::typeCode;
    }));
    laptop.node().enter(desk.key(), desk.sees(laptop).code);
    desk.node().approve(laptop.key());
    REQUIRE(eventually([&] { return areConnected(); }));
  }
  // The laptop uses the desk.
  void use() {
    laptop.node().use(desk.key(), {});
    REQUIRE(eventually([&] { return desk.sees(laptop).theirs == Access::asked; }));
    CHECK(desk.watching == 0);
    CHECK(!desk.controlled);
    desk.node().answer(laptop.key(), true);
    REQUIRE(eventually([&] { return isUsed(); }));
  }
  [[nodiscard]] bool isUsed() const { return desk.watching == 1 && desk.controlled; }
};

void say(Machine& from, const Machine& to, const std::string& text) {
  from.node().act(to.key(), [&](auto& session, auto& link) { session.say(text, link); });
}

} // namespace

TEST_CASE("two computers pair, and remember it") {
  Two two;
  two.pair();
  CHECK(two.desk.sees(two.laptop).name == "Laptop");
  CHECK(two.laptop.sees(two.desk).known);
  CHECK(two.desk.settings.known.size() == 1);
  CHECK(two.laptop.settings.known.size() == 1);
}

TEST_CASE("paired computers connect by themselves, whichever starts first") {
  Two two;
  two.pair();
  SUBCASE("after one was away") {
    two.desk.stop();
    CHECK(two.eventually([&] { return two.laptop.sees(two.desk).stage == Stage::away; }));
    two.world.run(10min);
    two.desk.start();
    CHECK(two.world.runUntil([&] { return two.areConnected(); }, 1s));
  }
  SUBCASE("after one crashed, and the other did not notice") {
    two.desk.crash();
    two.desk.start();
    CHECK(two.world.runUntil([&] { return two.areConnected(); }, 1s));
  }
  SUBCASE("when both call at the same time") {
    for (int round = 0; round < 50; ++round) {
      two.desk.crash();
      two.laptop.crash();
      two.desk.start();
      two.world.run(std::chrono::microseconds{two.world.random()() % 100'000});
      two.laptop.start();
      REQUIRE(two.world.runUntil([&] { return two.areConnected(); }, 1s));
    }
  }
  SUBCASE("when one has another address") {
    two.desk.stop();
    two.world.move(two.desk.host());
    two.desk.start();
    CHECK(two.world.runUntil([&] { return two.areConnected(); }, 1s));
  }
  // And that is one connection, which works in both directions.
  two.world.run(1min);
  REQUIRE(two.areConnected());
  say(two.laptop, two.desk, "hello");
  say(two.desk, two.laptop, "hello");
  CHECK(two.eventually([&] {
    return two.desk.sees(two.laptop).said.size() == 2 && two.laptop.sees(two.desk).said.size() == 2;
  }));
}

TEST_CASE("when one forgets the other, both do") {
  Two two;
  two.pair();
  const auto isForgotten = [&] {
    return two.desk.settings.known.empty() && two.laptop.settings.known.empty() &&
           !two.desk.sees(two.laptop).known && !two.laptop.sees(two.desk).known;
  };
  SUBCASE("at once") {
    two.laptop.node().forget(two.desk.key());
    CHECK(two.world.runUntil(isForgotten, 30s));
    CHECK(two.desk.wasTold(Notice::What::forgotten));
    CHECK(!two.laptop.wasTold(Notice::What::forgotten));
  }
  SUBCASE("or when the other one is back") {
    two.desk.stop();
    two.laptop.node().forget(two.desk.key());
    two.world.run(1min);
    two.desk.start();
    CHECK(two.world.runUntil(isForgotten, 30s));
  }
}

TEST_CASE("a wrong code or nobody there leaves nothing behind") {
  Two two;
  two.laptop.node().pair(two.desk.address());
  REQUIRE(two.eventually([&] { return two.laptop.sees(two.desk).stage == Stage::typeCode; }));
  two.laptop.node().enter(two.desk.key(), "wrong");
  CHECK(two.eventually([&] { return two.desk.view.computers.empty(); }));
  CHECK(two.eventually([&] { return two.laptop.view.computers.empty(); }));
  CHECK(two.laptop.wasTold(Notice::What::notPaired));
  CHECK(two.laptop.settings.known.empty());
  two.laptop.node().pair("no such computer");
  CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::noAnswer); }));
  CHECK(two.eventually([&] { return two.laptop.view.computers.empty(); }));
}

TEST_CASE("one uses the other after it was allowed, also after a lost connection") {
  Two two;
  two.pair();
  two.use();
  CHECK(two.eventually([&] { return two.laptop.sees(two.desk).watched == 7; }));

  SUBCASE("the one that uses it starts again by itself") {
    two.desk.node().act(two.laptop.key(), [](auto&, net::Link& link) { link.close(); });
    CHECK(two.eventually([&] { return !two.isUsed(); }));
    CHECK(two.world.runUntil([&] { return two.isUsed(); }, 3s));
  }
  SUBCASE("what was said stays") {
    say(two.laptop, two.desk, "hello");
    REQUIRE(two.eventually([&] { return two.desk.sees(two.laptop).said.size() == 1; }));
    two.laptop.node().act(two.desk.key(), [](auto&, net::Link& link) { link.close(); });
    CHECK(two.eventually([&] { return !two.isUsed(); }));
    CHECK(two.eventually([&] { return two.isUsed(); }));
    CHECK(two.laptop.sees(two.desk).said.size() == 1);
    CHECK(two.desk.sees(two.laptop).said.size() == 1);
  }
  SUBCASE("until it does not want to any more") {
    two.laptop.node().stopUsing(two.desk.key());
    CHECK(two.eventually([&] { return !two.desk.controlled && two.desk.watching == 0; }));
    CHECK(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::none; }));
    // The next time it has to ask again.
    two.laptop.node().use(two.desk.key(), {});
    CHECK(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
  }
  SUBCASE("or the other one ends it") {
    two.desk.node().answer(two.laptop.key(), false);
    CHECK(two.eventually([&] { return two.laptop.sees(two.desk).ours == Access::refused; }));
    CHECK(!two.desk.controlled);
    CHECK(two.desk.watching == 0);
  }
}

TEST_CASE("a trusted computer can come in without asking, also after a restart") {
  Two two;
  two.pair();
  two.desk.node().changeSettings(
      [&](Settings& settings) { settings.find(two.laptop.key())->withoutAsking = true; });
  two.desk.stop();
  two.laptop.node().use(two.desk.key(), {});
  two.world.run(1min);
  two.desk.start();
  CHECK(two.world.runUntil([&] { return two.isUsed(); }, 3s));
}

TEST_CASE("copied content goes to a computer that is used, and back") {
  Two two;
  two.pair();
  const clipboard::Content content{{{"text/plain", {std::byte{'h'}, std::byte{'i'}}}}};
  two.laptop.node().sendCopied(content); // Nobody uses anything yet.
  two.use();
  CHECK(!two.desk.copied);
  two.laptop.node().sendCopied(content);
  CHECK(two.eventually([&] { return two.desk.copied == content; }));
  two.desk.node().sendCopied(content);
  CHECK(two.eventually([&] { return two.laptop.copied == content; }));
}
