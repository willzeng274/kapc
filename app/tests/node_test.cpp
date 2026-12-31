#include "machine.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <thread>

using namespace std::chrono_literals;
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
    laptop.node().use(desk.key());
    REQUIRE(eventually([&] { return desk.sees(laptop).theirs == Access::asked; }));
    CHECK(desk.watching == 0);
    CHECK(!desk.controlled);
    desk.node().answer(laptop.key(), true);
    REQUIRE(eventually([&] { return isUsed(); }));
  }
  [[nodiscard]] bool isUsed() const { return desk.watching == 1 && desk.controlled; }
};

} // namespace

TEST_CASE("two computers pair, and remember it") {
  Two two;
  two.pair();
  CHECK(two.desk.sees(two.laptop).name == "Laptop");
  CHECK(two.laptop.sees(two.desk).known);
  CHECK(two.desk.settings.known.size() == 1);
  CHECK(two.laptop.settings.known.size() == 1);
}

namespace {

struct Three : Two {
  Machine tablet{world, "Tablet"};

  void pairAll() {
    pair();
    for (auto* const each : {&desk, &laptop}) {
      tablet.node().pair(each->address());
      REQUIRE(eventually([&] { return each->sees(tablet).stage == Stage::showCode; }));
      tablet.node().enter(each->key(), each->sees(tablet).code);
      each->node().approve(tablet.key());
      REQUIRE(eventually([&] { return tablet.sees(*each).stage == Stage::connected; }));
    }
  }
  // Someone rings, and the other one joins.
  void join(Machine& from, Machine& to) {
    from.node().ringUp(to.key());
    REQUIRE(eventually([&] { return to.view.call.ringing == from.key(); }));
    to.node().answerCall(from.key(), true);
    REQUIRE(eventually([&] { return to.view.call.isIn && from.view.call.isIn; }));
  }
  static std::set<std::string> names(const Machine& machine) {
    std::set<std::string> result;
    for (const auto& each : machine.view.call.others) {
      result.insert(each.name);
    }
    return result;
  }
};
using Names = std::set<std::string>;

} // namespace

TEST_CASE("a call begins once the other one joins, with closed microphones") {
  Two two;
  two.pair();
  two.laptop.node().ringUp(two.desk.key());
  REQUIRE(two.eventually([&] { return two.desk.view.call.ringing == two.laptop.key(); }));
  CHECK(two.eventually([&] { return two.laptop.view.call.calling.size() == 1; }));
  CHECK(two.laptop.hears == 0);
  CHECK(!two.laptop.isMicrophoneOpen);
  CHECK(!two.desk.isMicrophoneOpen);

  SUBCASE("they join") {
    two.desk.node().answerCall(two.laptop.key(), true);
    REQUIRE(two.eventually([&] {
      return two.laptop.view.call.others.size() == 1 && two.desk.view.call.others.size() == 1;
    }));
    CHECK(two.laptop.hears == 1);
    CHECK(two.desk.hears == 1);
    CHECK(!two.laptop.isMicrophoneOpen);
    CHECK(!two.desk.isMicrophoneOpen);
    CHECK(two.desk.view.call.others.front().name == "Laptop");
    CHECK(two.desk.view.call.others.front().isMuted);
    two.laptop.node().muteInCall(false);
    CHECK(two.eventually([&] { return !two.desk.view.call.others.front().isMuted; }));
    CHECK(two.laptop.isMicrophoneOpen);

    two.desk.node().muteOther(two.desk.view.call.others.front().id);
    CHECK(two.eventually([&] { return !two.laptop.isMicrophoneOpen; }));
    CHECK(two.laptop.wasTold(Notice::What::mutedInCall));
    CHECK(two.eventually([&] { return two.desk.view.call.others.front().isMuted; }));

    two.laptop.node().leaveCall();
    CHECK(two.eventually([&] { return !two.desk.view.call.isIn && two.desk.hears == 0; }));
    CHECK(two.laptop.hears == 0);
  }
  SUBCASE("they do not want to") {
    two.desk.node().answerCall(two.laptop.key(), false);
    CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::declinedCall); }));
    CHECK(two.laptop.view.call == session::CallView{});
    CHECK(two.laptop.hears == 0);
  }
  SUBCASE("nobody is there") {
    CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::noAnswerToCall); }));
    CHECK(two.eventually([&] { return two.desk.wasTold(Notice::What::missedCall); }));
    CHECK(two.desk.view.call == session::CallView{});
    // An answer that comes too late does nothing.
    two.desk.node().answerCall(two.laptop.key(), true);
    two.world.run(1s);
    CHECK(two.laptop.hears == 0);
    CHECK(two.desk.hears == 0);
  }
  SUBCASE("whoever rang gives up") {
    two.laptop.node().leaveCall();
    CHECK(two.eventually([&] { return !two.desk.view.call.ringing; }));
    CHECK(two.desk.wasTold(Notice::What::missedCall));
  }
  SUBCASE("both ring") {
    two.desk.node().ringUp(two.laptop.key());
    CHECK(two.eventually([&] { return two.laptop.hears == 1 && two.desk.hears == 1; }));
  }
}

TEST_CASE("a call goes on after a lost connection, and ends if that takes too long") {
  Three three;
  three.pair();
  three.join(three.laptop, three.desk);
  three.desk.node().muteInCall(false);
  three.world.cut(three.laptop.host(), true);
  three.world.run(15s);
  CHECK(three.desk.view.call.isIn);
  SUBCASE("it comes back") {
    three.world.cut(three.laptop.host(), false);
    CHECK(three.eventually([&] {
      return three.laptop.view.call.others.size() == 1 && three.desk.view.call.others.size() == 1;
    }));
    CHECK(three.desk.isMicrophoneOpen); // Still.
    CHECK(three.eventually([&] { return !three.laptop.view.call.others.front().isMuted; }));
  }
  SUBCASE("it does not") {
    CHECK(three.eventually([&] { return !three.desk.view.call.isIn; }));
    CHECK(!three.desk.isMicrophoneOpen);
    CHECK(three.desk.hears == 0);
    CHECK(three.eventually([&] { return !three.laptop.view.call.isIn; }));
  }
}

TEST_CASE("several people are in one call") {
  Three three;
  three.pairAll();
  three.join(three.laptop, three.desk);
  three.laptop.node().ringUp(three.tablet.key());
  REQUIRE(three.eventually([&] { return !three.tablet.view.call.alreadyIn.empty(); }));
  CHECK(three.tablet.view.call.alreadyIn == std::vector<std::string>{"Desk"});
  three.tablet.node().answerCall(three.laptop.key(), true);
  CHECK(three.eventually([&] { return Three::names(three.desk) == Names{"Laptop", "Tablet"}; }));
  CHECK(three.eventually([&] { return Three::names(three.tablet) == Names{"Laptop", "Desk"}; }));
  const auto idOf = [](const Machine& each) { return session::VoiceCall::idOf(each.key()); };

  SUBCASE("someone mutes one that is only reached through another") {
    three.desk.node().muteInCall(false);
    REQUIRE(three.eventually([&] { return three.desk.isMicrophoneOpen; }));
    three.tablet.node().muteOther(idOf(three.desk));
    CHECK(three.eventually([&] { return !three.desk.isMicrophoneOpen; }));
  }
  SUBCASE("whoever is in it already is not asked again") {
    three.desk.node().ringUp(three.tablet.key());
    three.world.run(1s);
    CHECK(!three.tablet.view.call.ringing);
    CHECK(three.desk.view.call.calling.empty());
  }
  SUBCASE("the one in the middle leaves") {
    three.laptop.node().leaveCall();
    CHECK(three.eventually([&] { return Three::names(three.desk) == Names{"Tablet"}; }));
    CHECK(three.desk.hears == 1);
    CHECK(three.laptop.hears == 0);
    CHECK(!three.laptop.view.call.isIn);
    three.desk.node().leaveCall();
    CHECK(three.eventually([&] { return three.tablet.hears == 0; }));
  }
  SUBCASE("someone at the edge leaves, and comes back") {
    three.desk.node().leaveCall();
    CHECK(three.eventually([&] { return Three::names(three.tablet) == Names{"Laptop"}; }));
    three.join(three.tablet, three.desk);
    CHECK(three.eventually([&] { return Three::names(three.laptop) == Names{"Desk", "Tablet"}; }));
  }
}

TEST_CASE("nobody echoes when all ring each other at the same moment") {
  Three three;
  three.pairAll();
  three.laptop.node().ringUp(three.desk.key());
  three.desk.node().ringUp(three.tablet.key());
  three.tablet.node().ringUp(three.laptop.key());
  for (int round = 0; round < 3; ++round) {
    three.world.run(1s);
    for (auto* const each : {&three.desk, &three.laptop, &three.tablet}) {
      if (const auto ringing = each->view.call.ringing) {
        each->node().answerCall(*ringing, true);
      }
    }
  }
  three.world.run(5s);
  // Everyone is there once.
  for (auto* const each : {&three.desk, &three.laptop, &three.tablet}) {
    CHECK(each->view.call.others.size() == 2);
    CHECK(Three::names(*each).size() == 2);
  }
}

TEST_CASE("there is one mouse pointer, wherever it is moved from") {
  Two two;
  const auto shape = [](const std::uint32_t colour) {
    return desktop::Pointer{.width = 3,
                            .height = 2,
                            .left = 1,
                            .top = 1,
                            .scale = 2,
                            .pixels = std::vector<std::uint32_t>(6, colour)};
  };
  two.desk.pointer = desktop::PointerPlace{.x = 160, .y = 45};
  two.desk.pointerShape = shape(0x80FF0000);
  two.pair();
  two.use();
  const auto seen = [&] { return two.laptop.sees(two.desk).pointerAt; };
  const auto looksLike = [&](const std::uint32_t colour) {
    const auto pointer = two.laptop.sees(two.desk).pointer;
    return pointer != nullptr && *pointer == shape(colour);
  };
  const auto moveTo = [&](Machine& from, const double x) {
    from.node().control(two.desk.key(), [x](auto& controller, auto& link) {
      controller.move({.screen = 7, .x = x, .y = 0.5}, link);
    });
  };

  // Nobody moved it from here yet.
  REQUIRE(two.eventually([&] { return seen() && looksLike(0x80FF0000); }));
  CHECK(!seen()->isOurs);
  CHECK(!seen()->isHidden);
  CHECK(seen()->screen == 7);
  CHECK(seen()->x == doctest::Approx(0.5).epsilon(0.01));
  CHECK(seen()->y == doctest::Approx(0.25).epsilon(0.01));
  CHECK(!two.desk.showsPointer); // The video goes without, or there would be two.

  moveTo(two.laptop, 0.25);
  CHECK(two.eventually([&] { return seen()->isOurs; }));
  two.world.run(1s);
  CHECK(seen()->isOurs);

  SUBCASE("it looks different") {
    two.desk.pointerShape = shape(0xFF00FF00);
    CHECK(two.eventually([&] { return looksLike(0xFF00FF00); }));
  }
  SUBCASE("a program hides it") {
    two.desk.pointer->isHidden = true;
    CHECK(two.world.runUntil([&] { return seen()->isHidden; }, 1s));
    two.desk.pointer->isHidden = false;
    CHECK(two.world.runUntil([&] { return !seen()->isHidden; }, 1s));
  }
  SUBCASE("a program shows a see-through one instead") {
    two.desk.pointerShape = shape(0x00FFFFFF);
    CHECK(two.world.runUntil([&] { return seen()->isHidden; }, 1s));
  }
  SUBCASE("whoever sits there moves it, and then we do again") {
    two.desk.pointer = desktop::PointerPlace{.x = 320 + 32, .y = 90};
    CHECK(two.world.runUntil([&] { return !seen()->isOurs && seen()->screen == 8; }, 1s));
    CHECK(seen()->x == doctest::Approx(0.1).epsilon(0.01));
    CHECK(seen()->who.empty());
    moveTo(two.laptop, 0.75);
    two.world.run(17ms);   // That is how often a view changes.
    CHECK(seen()->isOurs); // At once, whatever still arrives.
    two.world.run(1s);
    CHECK(seen()->isOurs);
  }
  SUBCASE("control is given back, and taken again") {
    two.laptop.node().changeUse(two.desk.key(), [](app::Use& use) { use.control = false; });
    CHECK(two.eventually([&] { return !seen()->isOurs; }));
    CHECK(seen()->x == doctest::Approx(0.25).epsilon(0.01));
    CHECK(!two.desk.showsPointer);
    two.laptop.node().changeUse(two.desk.key(), [](app::Use& use) { use.control = true; });
    CHECK(two.eventually([&] { return two.desk.controlled && looksLike(0x80FF0000); }));
    moveTo(two.laptop, 0.3);
    CHECK(two.eventually([&] { return seen()->isOurs; }));
  }
  SUBCASE("only the keyboard is allowed") {
    two.desk.node().changeSettings(
        [&](Settings& settings) { settings.find(two.laptop.key())->may.mouse = false; });
    CHECK(two.eventually([&] { return !two.laptop.sees(two.desk).mayUseMouse; }));
    two.desk.pointer->x = 32;
    CHECK(two.eventually([&] { return !seen()->isOurs; }));
  }
  SUBCASE("the connection is lost") {
    two.laptop.crash();
    two.laptop.start();
    REQUIRE(two.eventually([&] { return two.laptop.sees(two.desk).stage == Stage::connected; }));
    two.laptop.node().use(two.desk.key()); // It was allowed a moment ago, so nobody is asked.
    CHECK(two.eventually([&] { return seen() && !seen()->isOurs && looksLike(0x80FF0000); }));
    CHECK(!two.desk.showsPointer);
  }
  SUBCASE("someone else uses the computer too") {
    Machine tablet{two.world, "Tablet"};
    tablet.node().pair(two.desk.address());
    REQUIRE(two.eventually([&] { return two.desk.sees(tablet).stage == Stage::showCode; }));
    tablet.node().enter(two.desk.key(), two.desk.sees(tablet).code);
    two.desk.node().approve(tablet.key());
    REQUIRE(two.eventually([&] { return tablet.sees(two.desk).stage == Stage::connected; }));
    tablet.node().use(two.desk.key());
    REQUIRE(two.eventually([&] { return two.desk.sees(tablet).theirs == Access::asked; }));
    two.desk.node().answer(tablet.key(), true);
    REQUIRE(two.eventually([&] { return tablet.sees(two.desk).mayControl == true; }));
    CHECK(two.eventually([&] {
      const auto there = tablet.sees(two.desk).pointerAt;
      return there && !there->isOurs && there->who == "Laptop";
    }));
    moveTo(tablet, 0.9);
    CHECK(two.eventually([&] { return !seen()->isOurs && seen()->who == "Tablet"; }));
    CHECK(two.eventually([&] { return tablet.sees(two.desk).pointerAt->isOurs; }));
  }
}

TEST_CASE("the pointer stays in the pictures where the system does not say where it is") {
  Two two;
  two.pair();
  two.use();
  two.laptop.node().changeUse(two.desk.key(), [](app::Use& use) { use.control = false; });
  CHECK(two.eventually([&] { return two.desk.showsPointer; }));
  CHECK(!two.laptop.sees(two.desk).pointerAt);
}

TEST_CASE("two people use one computer at the same time") {
  Two two;
  two.pair();
  two.use();
  Machine tablet{two.world, "Tablet"};
  tablet.node().pair(two.desk.address());
  REQUIRE(two.eventually([&] { return two.desk.sees(tablet).stage == Stage::showCode; }));
  tablet.node().enter(two.desk.key(), two.desk.sees(tablet).code);
  two.desk.node().approve(tablet.key());
  REQUIRE(two.eventually([&] { return tablet.sees(two.desk).stage == Stage::connected; }));
  tablet.node().use(two.desk.key());
  REQUIRE(two.eventually([&] { return two.desk.sees(tablet).theirs == Access::asked; }));
  two.desk.node().answer(tablet.key(), true);
  REQUIRE(two.eventually([&] { return tablet.sees(two.desk).mayControl == true; }));
  CHECK(two.desk.watching == 2);

  constexpr input::Key kShift = 0x700E1;
  constexpr input::Key kLetter = 0x70004;
  const auto press = [&](Machine& from, const input::Key key) {
    from.node().control(two.desk.key(),
                        [&](auto& controller, auto& link) { controller.key(key, true, link); });
  };
  // One clicks while the other types.
  two.laptop.node().control(two.desk.key(), [](auto& controller, auto& link) {
    controller.button(input::Button::left, true, 1, link);
  });
  press(tablet, kLetter);
  press(tablet, kShift);
  press(two.laptop, kShift);
  CHECK(two.eventually([&] {
    return two.desk.buttonsDown.size() == 1 && two.desk.keysDown == std::set{kLetter, kShift};
  }));
  two.world.run(std::chrono::seconds{1});
  // Whoever leaves only lets go of what nobody else holds.
  tablet.crash();
  CHECK(two.eventually([&] { return two.desk.keysDown == std::set{kShift}; }));
  CHECK(two.desk.buttonsDown.size() == 1);
  CHECK(two.eventually([&] { return two.isUsed(); }));
}

TEST_CASE("someone may use only the mouse, or only the keyboard") {
  Two two;
  two.pair();
  two.use();
  constexpr input::Key kLetter = 0x70004;
  const auto useBoth = [&] {
    two.laptop.node().control(two.desk.key(), [](auto& controller, auto& link) {
      for (const bool down : {true, false}) {
        controller.key(kLetter, down, link);
      }
      controller.button(input::Button::left, true, 1, link);
    });
    two.world.run(std::chrono::seconds{1});
  };
  const auto allow = [&](const bool mouse, const bool keys) {
    two.desk.node().changeSettings([&](Settings& settings) {
      auto& may = settings.find(two.laptop.key())->may;
      may.mouse = mouse;
      may.keys = keys;
    });
    REQUIRE(two.eventually([&] {
      const auto seen = two.laptop.sees(two.desk);
      return seen.mayControl == (mouse || keys) && seen.mayUseMouse == mouse &&
             seen.mayUseKeys == keys;
    }));
  };
  useBoth();
  CHECK(two.desk.pressed.size() == 1);
  CHECK(two.desk.buttonsDown.size() == 1);
  allow(false, true);
  CHECK(two.desk.buttonsDown.empty()); // It does not stay down.
  useBoth();
  CHECK(two.desk.pressed.size() == 2);
  CHECK(two.desk.buttonsDown.empty());
  allow(true, false);
  useBoth();
  CHECK(two.desk.pressed.size() == 2);
  CHECK(!two.desk.sees(two.laptop).wantsInput); // Nobody is asked again and again.
}

TEST_CASE("paired computers connect by themselves, whichever starts first") {
  Two two;
  two.pair();
  // A window that shows pairing would take the keyboard from someone.
  const auto looksPaired = [](const Machine& one, const Machine& other) {
    const auto stage = one.sees(other).stage;
    return stage == Stage::away || stage == Stage::connected;
  };
  two.desk.onView = [&] { CHECK(looksPaired(two.desk, two.laptop)); };
  two.laptop.onView = [&] { CHECK(looksPaired(two.laptop, two.desk)); };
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
    CHECK(!two.desk.wasTold(Notice::What::notPaired));
    CHECK(!two.laptop.wasTold(Notice::What::notPaired));
  }
  SUBCASE("when one has another address") {
    two.desk.stop();
    two.world.move(two.desk.host());
    two.desk.start();
    CHECK(two.world.runUntil([&] { return two.areConnected(); }, 1s));
  }
  SUBCASE("when neither has an address of the other") {
    two.desk.stop();
    two.laptop.stop();
    two.desk.settings.known.front().addresses.clear();
    two.laptop.settings.known.front().addresses.clear();
    two.desk.start();
    two.laptop.start();
    CHECK(two.world.runUntil([&] { return two.areConnected(); }, 1s));
  }
  // And that is one connection, which works in both directions.
  two.world.run(1min);
  REQUIRE(two.areConnected());
  two.laptop.node().say(two.desk.key(), "hello");
  two.desk.node().say(two.laptop.key(), "hello");
  CHECK(two.eventually([&] {
    return two.desk.sees(two.laptop).said.size() == 2 && two.laptop.sees(two.desk).said.size() == 2;
  }));
}

TEST_CASE("the local network is used when it is there, and Tailscale when it is not") {
  Two two;
  two.pair();
  const auto isInTailnet = [&](const bool expected) {
    return two.areConnected() &&
           (two.laptop.sees(two.desk).path == app::Path::tailscale) == expected &&
           (two.desk.sees(two.laptop).path == app::Path::tailscale) == expected;
  };
  const auto setRoute = [&](Machine& at, const Machine& to, const app::Route route) {
    at.node().changeSettings([&](Settings& settings) { settings.find(to.key())->route = route; });
    at.node().refresh(to.key());
  };
  two.laptop.node().changeSettings([&](Settings& settings) {
    settings.find(two.desk.key())->addresses.push_back(two.desk.tailnetAddress());
  });
  CHECK(isInTailnet(false));
  SUBCASE("by itself") {
    two.world.leaveLocalNetwork(two.laptop.host(), true);
    CHECK(two.eventually([&] { return isInTailnet(true); }));
    SUBCASE("at once") {
      two.world.leaveLocalNetwork(two.laptop.host(), false);
    }
    SUBCASE("but not while someone uses it") {
      two.use();
      two.world.leaveLocalNetwork(two.laptop.host(), false);
      two.world.run(5min);
      CHECK(isInTailnet(true));
      two.laptop.node().stopUsing(two.desk.key());
    }
    CHECK(two.eventually([&] { return isInTailnet(false); }));
  }
  SUBCASE("or as someone chose, also during a session") {
    two.use();
    bool wasAway = false;
    two.laptop.onView = [&] {
      wasAway = wasAway || two.laptop.sees(two.desk).stage != Stage::connected;
    };
    setRoute(two.laptop, two.desk, app::Route::tailnet);
    CHECK(two.eventually([&] { return isInTailnet(true) && two.isUsed(); }));
    two.world.run(5min);
    CHECK(isInTailnet(true));
    setRoute(two.laptop, two.desk, app::Route::local);
    CHECK(two.eventually([&] { return isInTailnet(false) && two.isUsed(); }));
    CHECK(!wasAway);
  }
  SUBCASE("and one that is reached in both ways at once is not told about it") {
    for (int round = 0; round < 20; ++round) {
      two.laptop.crash();
      two.laptop.start();
      REQUIRE(two.world.runUntil([&] { return two.areConnected(); }, 1s));
    }
    CHECK(!two.desk.wasTold(Notice::What::notPaired));
    CHECK(!two.laptop.wasTold(Notice::What::notPaired));
  }
  SUBCASE("and what works is kept until the chosen one does") {
    two.world.leaveLocalNetwork(two.laptop.host(), true);
    CHECK(two.eventually([&] { return isInTailnet(true); }));
    setRoute(two.laptop, two.desk, app::Route::local);
    two.world.run(5min);
    CHECK(isInTailnet(true));
    two.world.leaveLocalNetwork(two.laptop.host(), false);
    CHECK(two.eventually([&] { return isInTailnet(false); }));
  }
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
    two.world.cut(two.desk.host(), true);
    CHECK(two.eventually([&] { return !two.isUsed(); }));
    two.world.cut(two.desk.host(), false);
    CHECK(two.world.runUntil([&] { return two.isUsed(); }, 5s));
  }
  SUBCASE("until it does not want to any more") {
    two.laptop.node().stopUsing(two.desk.key());
    CHECK(two.eventually([&] { return !two.desk.controlled && two.desk.watching == 0; }));
    CHECK(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::none; }));
    // The next time it has to ask again.
    two.laptop.node().use(two.desk.key());
    CHECK(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
  }
  SUBCASE("or the other one ends it") {
    two.desk.node().answer(two.laptop.key(), false);
    CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::ended); }));
    CHECK(two.eventually([&] { return !two.laptop.sees(two.desk).use; }));
    CHECK(!two.desk.controlled);
    CHECK(two.desk.watching == 0);
  }
}

TEST_CASE("what is said arrives when it can, and is not forgotten") {
  Two two;
  two.pair();
  two.desk.stop();
  two.laptop.node().say(two.desk.key(), "are you there?");
  two.world.run(1min);
  CHECK(!two.laptop.sees(two.desk).said.at(0).arrived);
  two.laptop.crash();
  two.laptop.start();
  two.desk.start();
  CHECK(two.eventually([&] {
    const auto said = two.laptop.sees(two.desk).said;
    return said.size() == 1 && said[0].arrived;
  }));
  CHECK(two.desk.sees(two.laptop).said.at(0).text == "are you there?");
  CHECK(two.desk.wasTold(Notice::What::said));
  CHECK(!two.laptop.wasTold(Notice::What::said));
  two.desk.node().clearTalk(two.laptop.key());
  CHECK(two.eventually([&] { return two.desk.sees(two.laptop).said.empty(); }));
  CHECK(two.laptop.sees(two.desk).said.size() == 1);
}

TEST_CASE("a file goes to another computer") {
  Two two;
  two.pair();
  const auto folder = std::filesystem::temp_directory_path() /
                      ("kapc-node-" + std::to_string(std::random_device{}()));
  std::filesystem::create_directory(folder);
  std::ofstream{folder / "report"} << std::string(10'000'000, 'x');
  const auto atDesk = [&] { return two.desk.sees(two.laptop).files; };
  const auto atLaptop = [&] { return two.laptop.sees(two.desk).files; };
  // Whether all of it is the same is found out on another thread, which takes real time.
  const auto isDone = [&](const auto& files) {
    for (int tries = 0; tries < 1000; ++tries) {
      const bool is = two.world.runUntil(
          [&] { return !files().empty() && files()[0].state == session::FileState::done; }, 1s);
      if (is) {
        return true;
      }
      std::this_thread::sleep_for(5ms);
    }
    return false;
  };

  two.laptop.node().offerFile(two.desk.key(), folder / "missing");
  CHECK(two.laptop.wasTold(Notice::What::notSent));
  two.laptop.node().offerFile(two.desk.key(), folder / "report");
  REQUIRE(two.eventually([&] { return atDesk().size() == 1; }));
  CHECK(two.desk.wasTold(Notice::What::offered));
  two.desk.node().acceptFile(two.laptop.key(), atDesk()[0].id, folder / "received");
  REQUIRE(two.eventually([&] { return atDesk()[0].moved > 0; }));
  SUBCASE("it arrives") {
    CHECK(isDone(atDesk));
    CHECK(isDone(atLaptop));
    CHECK(two.desk.files[two.laptop.key()].empty()); // Nothing is left to go on with.
    CHECK(std::filesystem::file_size(folder / "received") == 10'000'000);
  }
  SUBCASE("also when the connection is lost in between") {
    two.world.cut(two.laptop.host(), true);
    CHECK(two.eventually([&] {
      return atDesk()[0].state == session::FileState::waiting &&
             atLaptop()[0].state == session::FileState::waiting;
    }));
    CHECK(!std::filesystem::exists(folder / "received"));
    two.laptop.notices.clear();
    two.laptop.node().offerFile(two.desk.key(), folder / "report");
    CHECK(two.laptop.wasTold(Notice::What::notSent));
    two.world.cut(two.laptop.host(), false);
    CHECK(isDone(atDesk));
    CHECK(std::filesystem::file_size(folder / "received") == 10'000'000);
  }
  SUBCASE("also when a computer starts again in between") {
    SUBCASE("the one that wants it") {
      two.desk.crash();
      two.desk.start();
    }
    SUBCASE("the one that sends it") {
      two.laptop.stop();
      two.laptop.start();
    }
    SUBCASE("both") {
      two.desk.crash();
      two.laptop.crash();
      two.desk.start();
      two.laptop.start();
    }
    CHECK(isDone(atDesk));
    CHECK(isDone(atLaptop));
    CHECK(std::filesystem::file_size(folder / "received") == 10'000'000);
  }
  two.desk.stop(); // Windows does not remove files that are open.
  two.laptop.stop();
  std::filesystem::remove_all(folder);
}

TEST_CASE("someone who may not use a computer is told, and can ask again") {
  Two two;
  two.pair();
  for (int time = 0; time < 2; ++time) {
    two.laptop.notices.clear();
    two.laptop.node().use(two.desk.key());
    REQUIRE(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
    two.desk.node().answer(two.laptop.key(), false);
    CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::refused); }));
    CHECK(two.eventually([&] { return !two.laptop.sees(two.desk).use; }));
  }
}

TEST_CASE("both computers can pause, stop and start again") {
  Two two;
  two.pair();
  two.use();
  const auto change = [&](const auto& how) { two.laptop.node().changeUse(two.desk.key(), how); };
  const auto isStill = [&] { return two.desk.watching == 0 && !two.desk.controlled; };

  SUBCASE("the one that uses it pauses") {
    change([](app::Use& use) { use.paused = true; });
    CHECK(two.eventually([&] { return two.desk.sees(two.laptop).pausedForThem.byThem; }));
    CHECK(isStill());
    change([](app::Use& use) { use.paused = false; });
  }
  SUBCASE("the one that is used pauses, also over a lost connection") {
    two.desk.node().pauseForThem(two.laptop.key(), true);
    CHECK(two.eventually([&] { return two.laptop.sees(two.desk).paused.byThem; }));
    CHECK(isStill());
    two.world.cut(two.desk.host(), true);
    CHECK(two.eventually([&] { return two.laptop.sees(two.desk).stage == Stage::away; }));
    two.world.cut(two.desk.host(), false);
    CHECK(two.eventually([&] { return two.laptop.sees(two.desk).paused.byThem; }));
    two.world.run(1min);
    CHECK(isStill());
    two.desk.node().pauseForThem(two.laptop.key(), false);
  }
  SUBCASE("the one that uses it stops") {
    change([](app::Use& use) { use.show = false; });
    CHECK(two.eventually(isStill));
    CHECK(two.desk.sees(two.laptop).theirs == Access::allowed);
    change([](app::Use& use) { use.show = true; });
  }
  SUBCASE("the one that is used stops") {
    two.desk.node().stopShowing(two.laptop.key());
    CHECK(two.eventually([&] {
      const auto use = two.laptop.sees(two.desk).use;
      return use && !use->show;
    }));
    CHECK(isStill());
    change([](app::Use& use) { use.show = true; });
  }
  SUBCASE("the one that is used keeps its mouse for a while") {
    const auto isOnlyWatched = [&] {
      return !two.desk.controlled && two.desk.watching == 1 &&
             two.laptop.sees(two.desk).mayControl == false;
    };
    two.desk.node().keepInput(two.laptop.key(), true);
    CHECK(two.eventually(isOnlyWatched));
    // The other one cannot change that, whether it asks again or connects again.
    change([](app::Use& use) { use.control = false; });
    change([](app::Use& use) { use.control = true; });
    CHECK(!two.world.runUntil([&] { return two.desk.controlled; }, 5s));
    two.laptop.crash();
    two.laptop.start();
    two.laptop.node().use(two.desk.key());
    CHECK(two.eventually(isOnlyWatched));
    CHECK(!two.world.runUntil([&] { return two.desk.controlled; }, 5s));
    two.desk.node().keepInput(two.laptop.key(), false);
  }
  CHECK(two.eventually([&] { return two.isUsed(); }));
}

TEST_CASE("whoever sits at a computer can end what another one only just started") {
  for (int round = 0; round < 40; ++round) {
    Two two;
    two.world.random().discard(static_cast<unsigned long long>(round));
    two.pair();
    two.laptop.node().use(two.desk.key());
    REQUIRE(two.eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
    two.desk.node().answer(two.laptop.key(), true);
    two.world.run(std::chrono::milliseconds{round});
    const bool takesBack = round % 2 == 0;
    takesBack ? two.desk.node().keepInput(two.laptop.key(), true)
              : two.desk.node().stopShowing(two.laptop.key());
    two.world.run(5s);
    const auto use = two.laptop.sees(two.desk).use;
    REQUIRE(use);
    // Both agree, also when it was too early to count.
    CHECK(!two.desk.controlled);
    CHECK((two.desk.watching == 1) == use->show);
    CHECK(use->show == takesBack);
  }
}

TEST_CASE("a computer stays awake for another, and that one knows whether it does") {
  Two two;
  two.pair();
  const auto staysAwake = [&] { return two.laptop.sees(two.desk).staysAwake; };
  const auto wants = [&] { return two.desk.settings.find(two.laptop.key())->wantsUsAwake; };
  CHECK(two.eventually([&] { return staysAwake() == false; }));
  two.laptop.node().keepAwake(two.desk.key(), true);
  CHECK(two.eventually([&] { return staysAwake() == true; }));
  CHECK(wants());
  two.desk.crash();
  two.laptop.crash();
  two.desk.start();
  CHECK(wants());
  two.laptop.start();
  CHECK(two.eventually([&] { return staysAwake() == true; }));
  two.laptop.node().keepAwake(two.desk.key(), false);
  CHECK(two.eventually([&] { return staysAwake() == false; }));
  CHECK(!wants());
}

TEST_CASE("a trusted computer can come in without asking, also after a restart") {
  Two two;
  two.pair();
  two.desk.node().changeSettings(
      [&](Settings& settings) { settings.find(two.laptop.key())->withoutAsking = true; });
  two.desk.stop();
  two.laptop.node().use(two.desk.key());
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

  // Until the one that uses it does not want that.
  two.laptop.copied.reset();
  two.desk.copied.reset();
  two.laptop.node().changeUse(two.desk.key(), [](app::Use& use) { use.clipboard = false; });
  two.laptop.node().sendCopied(content);
  two.desk.node().sendCopied(content);
  two.world.run(10s);
  CHECK(!two.laptop.copied);
  CHECK(!two.desk.copied);
}

TEST_CASE("a held modifier and drag survive normal silence but not a dead controller") {
  Two two;
  two.pair();
  two.use();
  constexpr input::Key shift = 0x700E1; // USB HID left shift
  const auto hold = [&] {
    two.laptop.node().control(two.desk.key(), [&](auto& controller, auto& link) {
      controller.key(shift, true, link);
      controller.button(input::Button::left, true, 1, link);
    });
  };
  const auto held = [&] {
    return two.desk.keysDown.contains(shift) && two.desk.buttonsDown.contains(input::Button::left);
  };
  const auto released = [&] { return two.desk.keysDown.empty() && two.desk.buttonsDown.empty(); };
  hold();
  REQUIRE(two.world.runUntil(held, 1s));
  two.world.run(30s);
  REQUIRE(held());

  SUBCASE("the controller crashes") {
    two.laptop.crash();
    CHECK(two.world.runUntil(released, 2s));
    CHECK(two.desk.watching == 1);
  }
  SUBCASE("the network hangs") {
    constexpr input::Key letter = 0x70004;
    constexpr input::Key other = 0x70005;
    const auto type = [&](const input::Key key) {
      two.laptop.node().control(two.desk.key(), [&](auto& controller, auto& link) {
        controller.key(key, true, link);
        controller.key(key, false, link);
      });
    };
    const auto typed = [&] {
      std::vector<input::Key> keys;
      for (const auto key : two.desk.pressed) {
        if (key == letter || key == other) {
          keys.push_back(key);
        }
      }
      return keys;
    };
    std::chrono::seconds time{};
    SUBCASE("for one second") {
      time = 1s;
    }
    SUBCASE("for three") {
      time = 3s;
    }
    SUBCASE("for ten") {
      time = 10s;
    }
    CAPTURE(time.count());
    const bool isLong = time > 2s;
    two.world.cut(two.laptop.host(), true);
    two.world.run(time - 500ms);
    CHECK(released() == isLong);
    type(letter);
    two.laptop.node().control(two.desk.key(), [&](auto& controller, auto& link) {
      controller.button(input::Button::left, false, 1, link);
      controller.button(input::Button::right, true, 1, link);
      controller.button(input::Button::right, false, 1, link);
    });
    type(other);
    two.world.run(500ms);
    two.world.cut(two.laptop.host(), false);
    CHECK(two.eventually([&] { return typed().size() == 2; }));
    CHECK(typed() == std::vector{letter, other});
    two.world.run(1s);
    CHECK(two.desk.keysDown == std::set{shift}); // It still is, over there.
    CHECK(two.desk.buttonsDown.empty());
    CHECK(two.laptop.wasTold(Notice::What::hung) == isLong);
    CHECK(two.isUsed());
  }
  SUBCASE("the connection is lost") {
    two.world.cut(two.laptop.host(), true);
    two.world.run(20s);
    CHECK(released());
    two.world.cut(two.laptop.host(), false);
    REQUIRE(two.eventually([&] { return two.isUsed(); }));
    CHECK(released());
    hold();
    CHECK(two.world.runUntil(held, 1s));
  }
  SUBCASE("the host pauses") {
    two.desk.node().pauseForThem(two.laptop.key(), true);
    CHECK(released());
  }
}

TEST_CASE("opening Add device before the local network is allowed still finds a neighbour") {
  Two two;
  two.world.cut(two.laptop.host(), true);
  two.laptop.node().look();
  two.world.run(4s);
  CHECK_FALSE(two.laptop.sees(two.desk).nearby);
  two.world.cut(two.laptop.host(), false);
  CHECK(two.world.runUntil([&] { return two.laptop.sees(two.desk).nearby; }, 3s));
  two.laptop.node().look(false);
  two.world.run(30s);
  CHECK_FALSE(two.laptop.sees(two.desk).nearby);
}

TEST_CASE("each thing that another computer may do can be switched off while it does it") {
  Two two;
  two.pair();
  two.use();
  const auto set = [&](const session::May& may) {
    two.desk.node().changeSettings([&](Settings& settings) { settings.known.front().may = may; });
  };

  set({.mouse = false, .keys = false});
  CHECK(two.eventually([&] { return !two.desk.controlled; }));
  CHECK(two.desk.watching == 1);
  CHECK(two.eventually([&] { return two.laptop.sees(two.desk).mayControl == false; }));
  CHECK(two.eventually([&] { return two.desk.sees(two.laptop).wantsInput; }));

  set({.screen = false});
  CHECK(two.eventually([&] { return two.desk.watching == 0 && two.desk.controlled; }));
  CHECK(
      two.eventually([&] { return two.laptop.sees(two.desk).dark == session::Dark::notAllowed; }));
  CHECK(two.eventually([&] { return two.desk.sees(two.laptop).wantsScreen; }));

  set({});
  CHECK(two.eventually([&] { return two.isUsed(); }));
  CHECK(two.eventually([&] { return !two.desk.sees(two.laptop).wantsScreen; }));
}

TEST_CASE("a computer that may not use the clipboard does not get what is copied") {
  Two two;
  two.pair();
  two.desk.node().changeSettings(
      [](Settings& settings) { settings.known.front().may.clipboard = false; });
  two.use();
  const clipboard::Content copied{{{.type = "text/plain", .bytes = {std::byte{'x'}}}}};
  two.desk.node().sendCopied(copied);
  two.laptop.node().sendCopied(copied);
  CHECK(!two.world.runUntil([&] { return two.desk.copied || two.laptop.copied; }, 5s));
}

TEST_CASE("an invitation pairs without a code, and allows nothing yet") {
  Two two;
  session::Invitation invitation;
  two.desk.node().invite({two.desk.address(), two.desk.tailnetAddress()}, 60s,
                         [&](const auto& made) { invitation = made; });
  two.laptop.node().join(invitation);
  REQUIRE(two.eventually([&] { return two.areConnected(); }));
  for (const auto* const machine : {&two.desk, &two.laptop}) {
    const auto& known = machine->settings.known.front();
    CHECK(known.may ==
          session::May{.screen = false, .mouse = false, .keys = false, .clipboard = false});
  }

  // Every address of it is kept, because the first that worked may not always be there.
  CHECK(two.laptop.settings.known.front().addresses.size() == 2);

  // Someone else who sees it later is too late.
  Machine stranger{two.world, "Stranger"};
  stranger.node().join(invitation);
  CHECK(two.eventually([&] { return stranger.wasTold(Notice::What::notPaired); }));
  CHECK(two.desk.settings.known.size() == 1);
  CHECK(!two.desk.wasTold(Notice::What::notPaired)); // Nobody there did anything.

  // The one that invited can ask for the screen at once, and gets nothing until it may.
  two.desk.node().use(two.laptop.key());
  CHECK(two.eventually([&] { return two.laptop.sees(two.desk).wantsScreen; }));
  CHECK(two.laptop.watching == 0);
  CHECK(!two.laptop.controlled);
}

TEST_CASE("a computer never pairs with itself") {
  Two two;
  session::Invitation invitation;
  two.desk.node().invite({two.desk.address()}, 60s, [&](const auto& made) { invitation = made; });
  SUBCASE("with its own invitation, which is still good for another one") {
    two.desk.node().join(invitation);
    CHECK(two.desk.wasTold(Notice::What::itself));
    static_cast<void>(two.world.runUntil([] { return false; }, 5s));
    CHECK(two.desk.settings.known.empty());
    two.laptop.node().join(invitation);
    CHECK(two.eventually([&] { return two.areConnected(); }));
  }
  SUBCASE("at its own address") {
    two.desk.node().pair(two.desk.address());
    CHECK(two.eventually([&] { return two.desk.wasTold(Notice::What::itself); }));
    CHECK(two.desk.settings.known.empty());
  }
}

TEST_CASE("an invitation ends, and only works for who made it") {
  Two two;
  session::Invitation invitation;
  two.desk.node().invite({two.desk.address()}, 10s, [&](const auto& made) { invitation = made; });
  SUBCASE("too late") {
    static_cast<void>(two.world.runUntil([] { return false; }, 11s));
  }
  SUBCASE("another secret") {
    invitation.secret = net::makeKeyPair().secret;
  }
  SUBCASE("another computer at the same address") {
    invitation.key = net::makeKeyPair().open;
  }
  two.laptop.node().join(invitation);
  CHECK(!two.world.runUntil([&] { return two.areConnected(); }, 60s));
  CHECK(two.desk.settings.known.empty());
  CHECK(two.laptop.settings.known.empty());
}

TEST_CASE("nobody can use a computer that is closed, not even who may do it at any time") {
  Two two;
  two.pair();
  two.desk.node().changeSettings(
      [](Settings& settings) { settings.known.front().withoutAsking = true; });
  two.laptop.node().use(two.desk.key());
  REQUIRE(two.eventually([&] { return two.isUsed(); }));

  two.desk.node().close(true);
  CHECK(two.eventually([&] { return two.desk.watching == 0 && !two.desk.controlled; }));
  CHECK(two.eventually([&] { return two.laptop.wasTold(Notice::What::ended); }));
  two.laptop.node().use(two.desk.key());
  CHECK(!two.world.runUntil([&] { return two.desk.watching > 0 || two.desk.controlled; }, 10s));

  two.desk.node().close(false);
  two.laptop.node().use(two.desk.key());
  CHECK(two.eventually([&] { return two.isUsed(); }));
}

TEST_CASE("a computer tells the others how it is, and what each may do") {
  using session::Allows;
  Two two;
  two.pair();
  const auto about = [&] { return two.laptop.sees(two.desk).about; };
  CHECK(!about());

  const desktop::Status status{.system = "Test 1", .battery = 80, .isCharging = true};
  two.desk.node().setStatus(status, true, false);
  REQUIRE(two.eventually([&] { return about().has_value(); }));
  CHECK(about()->status == status);
  CHECK(about()->screen == Allows::yes);
  CHECK(about()->input == Allows::notTheSystem);

  two.desk.node().changeSettings(
      [](Settings& settings) { settings.known.front().may.screen = false; });
  CHECK(two.eventually([&] { return about()->screen == Allows::no; }));
  two.desk.node().setStatus({.system = "Test 1", .isLocked = true}, true, true);
  CHECK(two.eventually([&] { return about()->status.isLocked && !about()->status.battery; }));
  two.desk.node().setSlowWifi(true);
  CHECK(two.eventually([&] { return about()->isOnSlowWifi; }));
  CHECK(about()->status.isLocked);
  two.desk.node().close(true);
  CHECK(two.eventually([&] { return about()->isClosed; }));

  // Both know when they last saw each other, also after a restart.
  two.desk.stop();
  CHECK(two.eventually([&] { return two.laptop.sees(two.desk).stage != Stage::connected; }));
  CHECK(!about());
  CHECK(two.laptop.sees(two.desk).lastSeen > std::chrono::system_clock::now() - 1min);
}

TEST_CASE("a computer can be shared, with no more than one may do itself") {
  using session::Allows;
  Two two; // The desk is shared by the laptop, with a third one.
  two.pair();
  Machine friends{two.world, "Friend"};
  const auto may = [&](const session::May& own) {
    two.desk.node().changeSettings(
        [&](Settings& settings) { settings.find(two.laptop.key())->may = own; });
  };
  const auto share = [&](const std::chrono::system_clock::time_point until) {
    session::Invitation invitation;
    friends.node().invite({friends.address()}, 60s, [&](const auto& made) { invitation = made; });
    two.laptop.node().share(two.desk.key(), {.invitation = invitation, .may = {}, .until = until});
  };
  const auto isShared = [&] {
    return !friends.settings.known.empty() && !friends.view.computers.empty() &&
           friends.sees(two.desk).stage == Stage::connected;
  };

  SUBCASE("not before someone there allowed it") {
    may({.mouse = false, .keys = false});
    share({});
    REQUIRE(two.eventually([&] { return two.desk.sees(two.laptop).wantsShare; }));
    CHECK(!isShared());
    SUBCASE("who may say no") {
      two.desk.node().refuseShare(two.laptop.key());
      may({.mouse = false, .keys = false, .share = true});
      CHECK(!two.world.runUntil(isShared, 10s));
    }
    SUBCASE("who may say yes") {
      may({.mouse = false, .keys = false, .share = true});
      REQUIRE(two.eventually(isShared));
      const auto* const known = two.desk.settings.find(friends.key());
      REQUIRE(known != nullptr);
      CHECK(known->may ==
            session::May{.screen = true, .mouse = false, .keys = false, .clipboard = true});
      CHECK(known->sharedBy == two.laptop.key());
      friends.node().use(two.desk.key());
      CHECK(two.eventually([&] { return two.desk.watching > 0; }));

      SUBCASE("and may less as soon as the one that shared it does") {
        two.desk.node().changeSettings([&](Settings& settings) {
          settings.find(friends.key())->may.mouse = true;
          settings.find(friends.key())->may.keys = true;
        });
        may({.screen = false, .mouse = false, .keys = false, .share = true});
        const auto left = two.desk.settings.find(friends.key())->may;
        CHECK(!left.screen);
        CHECK(left.allInput()); // Someone allowed this one by itself.
        CHECK(two.eventually([&] { return two.desk.watching == 0; }));
      }
      SUBCASE("and it ends together with the one that shared it") {
        two.desk.node().forget(two.laptop.key());
        CHECK(two.desk.settings.known.empty());
        CHECK(two.eventually([&] { return friends.settings.known.empty(); }));
      }
      SUBCASE("or when the friend gives it back") {
        friends.node().forget(two.desk.key());
        CHECK(two.eventually([&] { return two.desk.settings.find(friends.key()) == nullptr; }));
        CHECK(two.areConnected());
      }
    }
  }
  SUBCASE("only until its end") {
    may({.share = true});
    share(std::chrono::system_clock::now() - 1s);
    static_cast<void>(two.world.runUntil([] { return false; }, 10s));
    CHECK(two.desk.settings.find(friends.key()) == nullptr);
  }
}

TEST_CASE("two computers behind routers leave the relay as soon as they can") {
  using app::Path;
  Two two;
  two.world.moveIn(two.desk.host(), 1);
  two.world.moveIn(two.laptop.host(), 2);
  const auto pathIs = [&](const Path path) {
    return two.areConnected() && two.laptop.sees(two.desk).path == path &&
           two.desk.sees(two.laptop).path == path;
  };
  const auto pair = [&] {
    session::Invitation invitation;
    const auto address = net::toString(two.world.relayAddress(two.desk.host()));
    two.desk.node().invite({address}, 60s, [&](const auto& made) { invitation = made; });
    two.laptop.node().join(invitation);
    REQUIRE(two.eventually([&] { return two.areConnected(); }));
  };

  SUBCASE("and come back to it when they have to") {
    pair();
    CHECK(two.eventually([&] { return pathIs(Path::direct); }));
    two.world.setRouter(1, {.lets = false});
    CHECK(two.eventually([&] { return pathIs(Path::relay); }));
    two.world.setRouter(1, {});
    CHECK(two.eventually([&] { return pathIs(Path::direct); }));
    // With other addresses, as after a move to another network.
    two.world.moveIn(two.laptop.host(), 3);
    CHECK(two.eventually([&] { return pathIs(Path::direct); }));
  }
  SUBCASE("but stay where no router lets them through") {
    two.world.setRouter(1, {.changesPorts = true});
    two.world.setRouter(2, {.changesPorts = true});
    pair();
    two.world.run(1min);
    CHECK(pathIs(Path::relay));
  }
}

TEST_CASE("a session goes on over the relay when the local network ends, and comes back") {
  using app::Path;
  Two two;
  two.pair();
  // Both know the relay of the other, and after a restart it is there a moment later than the
  // local network.
  for (auto* const each : {&two.laptop, &two.desk}) {
    each->waitAtRelay();
  }
  two.world.run(5s);
  for (auto* const each : {&two.laptop, &two.desk}) {
    each->leaveRelay();
    each->start();
  }
  REQUIRE(two.eventually([&] { return two.areConnected(); }));
  two.world.run(1s);
  two.laptop.waitAtRelay();
  two.desk.waitAtRelay();
  two.use();
  REQUIRE(two.laptop.sees(two.desk).path == Path::local);

  bool wasLost = false;
  const auto comeBy = [&](const Path path, const std::chrono::milliseconds most) {
    return two.world.runUntil(
        [&] {
          wasLost = wasLost || !two.areConnected();
          return two.areConnected() && two.laptop.sees(two.desk).path == path;
        },
        most);
  };
  // As with a Wi-Fi extender that keeps its computers apart from the others. The internet works.
  two.world.leaveLocalNetwork(two.desk.host(), true);
  CHECK(comeBy(Path::relay, 4s));
  CHECK(two.isUsed());
  two.world.leaveLocalNetwork(two.desk.host(), false);
  CHECK(comeBy(Path::local, 90s));
  CHECK(two.isUsed());
  CHECK(!wasLost);
}

TEST_CASE("a session returns to the local network where the other computer has a new address") {
  using app::Path;
  Two two;
  two.pair();
  two.laptop.waitAtRelay();
  two.desk.waitAtRelay();
  two.world.run(5s);
  two.use();
  // The desk moves to a Wi-Fi extender. At first the others at home only reach it through the
  // router.
  for (auto* const each : {&two.laptop, &two.desk}) {
    two.world.moveIn(each->host(), 1);
  }
  two.world.leaveLocalNetwork(two.desk.host(), true);
  REQUIRE(two.eventually([&] { return two.laptop.sees(two.desk).path == Path::direct; }));
  two.world.run(10s);
  // The connection to the relay is a new one there, a little later.
  for (auto* const each : {&two.laptop, &two.desk}) {
    each->node().setMeetingPlace({});
    each->waitAtRelay();
  }
  two.world.run(10s);
  two.world.leaveLocalNetwork(two.desk.host(), false);
  CHECK(two.world.runUntil([&] { return two.laptop.sees(two.desk).path == Path::local; }, 90s));
  CHECK(two.isUsed());
}

TEST_CASE("paired computers find each other again from anywhere, without an invitation") {
  using app::Path;
  Two two;
  two.laptop.waitAtRelay();
  two.desk.waitAtRelay();
  const auto comeBy = [&](const Path path) {
    return two.eventually([&] {
      return two.areConnected() && two.laptop.sees(two.desk).path == path &&
             two.desk.sees(two.laptop).path == path;
    });
  };
  const auto leaveHome = [&] {
    two.world.moveIn(two.desk.host(), 1);
    two.world.moveIn(two.laptop.host(), 2);
  };
  SUBCASE("through routers, and back at home") {
    two.pair();
    leaveHome();
    CHECK(comeBy(Path::direct));
    two.world.moveIn(two.laptop.host(), 1);
    CHECK(comeBy(Path::local));
  }
  SUBCASE("where no router lets them through, also after both started again") {
    two.pair();
    two.world.setRouter(1, {.changesPorts = true});
    two.world.setRouter(2, {.changesPorts = true});
    leaveHome();
    two.world.setRouter(1, {.changesPorts = true});
    two.world.setRouter(2, {.changesPorts = true});
    CHECK(comeBy(Path::relay));
    two.desk.crash();
    two.laptop.crash();
    two.desk.start();
    two.laptop.start();
    CHECK(comeBy(Path::relay));
    two.use();
  }
  SUBCASE("without losing the connection, also when they were never at the relay before") {
    two.pair();
    REQUIRE(two.laptop.sees(two.desk).path == Path::local);
    two.world.run(5s);
    two.world.leaveLocalNetwork(two.laptop.host(), true);
    CHECK(two.world.runUntil([&] { return two.laptop.sees(two.desk).path == Path::relay; }, 4s));
    CHECK(two.areConnected());
  }
  SUBCASE("unless someone does not want that") {
    two.desk.node().changeSettings([](Settings& settings) { settings.fromAnywhere = false; });
    two.pair();
    CHECK(two.laptop.settings.find(two.desk.key())->meetsAs.empty());
    CHECK(!two.desk.node().isExpecting());
    CHECK(two.laptop.node().isExpecting());
  }
}

TEST_CASE("another computer runs commands here, once and only if it may") {
  using session::Order;
  using shell::Ended;
  Two two; // The laptop runs them on the desk.
  two.pair();
  const session::CommandId id{1, 2, 3};
  const auto run = [&] { two.laptop.node().run(two.desk.key(), id, {.command = "make test"}); };
  const auto allow = [&](const bool on) {
    two.desk.node().changeSettings(
        [&](Settings& settings) { settings.find(two.laptop.key())->may.shell = on; });
  };
  const auto order = [&] { return two.laptop.orders[id]; };
  const auto write = [&](const std::string& text) {
    two.desk.commands.front()->output += text;
    two.desk.node();
  };

  SUBCASE("someone is asked first, and reads what it is") {
    run();
    REQUIRE(two.eventually([&] { return !two.desk.sees(two.laptop).wantsShell.empty(); }));
    CHECK(two.desk.sees(two.laptop).wantsShell == "make test");
    CHECK(two.eventually([&] { return order().waits; }));
    CHECK(two.desk.commands.empty());
    SUBCASE("a no") {
      two.desk.node().refuseShell(two.laptop.key());
      CHECK(two.eventually([&] { return order().state == Order::State::notStarted; }));
      allow(true);
      two.world.run(5s);
      CHECK(two.desk.commands.empty());
    }
    SUBCASE("a yes") {
      allow(true);
      REQUIRE(two.eventually([&] { return two.desk.commands.size() == 1; }));
      CHECK(two.eventually([&] { return two.desk.wasTold(Notice::What::runs); }));
      write("fine\n");
      two.desk.commands.front()->ended = {.how = Ended::How::exited, .code = 2};
      CHECK(two.eventually([&] { return order().state == Order::State::exited; }));
      CHECK(order().output == "fine\n");
      CHECK(order().code == 2);
    }
  }
  SUBCASE("someone allowed it before") {
    allow(true);
    run();
    REQUIRE(two.eventually([&] { return two.desk.commands.size() == 1; }));
    SUBCASE("it goes on without a connection, and nothing is missing or there twice") {
      std::string all;
      for (int line = 0; line < 200; ++line) {
        const auto text = "line " + std::to_string(line) + "\n";
        all += text;
        write(text);
        two.world.cut(two.laptop.host(), line % 40 > 20);
        two.world.run(500ms);
      }
      two.world.cut(two.laptop.host(), false);
      two.desk.commands.front()->ended = {.how = Ended::How::exited};
      CHECK(two.eventually([&] { return order().state == Order::State::exited; }));
      CHECK(order().output == all);
      CHECK(two.desk.commands.size() == 1);
    }
    SUBCASE("only so many at once, and whoever sent one more hears of it") {
      constexpr std::uint8_t kMany = 100;
      for (std::uint8_t each = 1; each <= kMany; ++each) {
        two.laptop.node().run(two.desk.key(), {0, each}, {.command = "make"});
      }
      CHECK(two.eventually(
          [&] { return two.laptop.orders[{0, kMany}].state == Order::State::notStarted; }));
      CHECK(two.desk.commands.size() < kMany);
    }
    SUBCASE("a result is kept for a day") {
      write("fine\n");
      two.desk.commands.front()->ended = {.how = Ended::How::exited};
      REQUIRE(two.eventually([&] { return order().state == Order::State::exited; }));
      const auto askAgain = [&] {
        two.laptop.orders.clear();
        two.laptop.node().run(two.desk.key(), id, {});
        return two.eventually([&] { return order().isOver(); });
      };
      two.world.run(1h);
      CHECK(askAgain());
      CHECK(order().output == "fine\n");
      two.world.run(24h);
      CHECK(askAgain());
      CHECK(order().state == Order::State::unknown);
      CHECK(order().output.empty());
      CHECK(two.desk.commands.size() == 1);
    }
    SUBCASE("it does not start again after a crash") {
      two.desk.crash();
      two.desk.start();
      CHECK(two.eventually([&] { return order().state == Order::State::unknown; }));
      CHECK(two.desk.commands.size() == 1);
    }
    SUBCASE("whoever sent it can stop it") {
      two.laptop.node().stopCommand(two.desk.key(), id);
      CHECK(two.eventually([&] { return order().state == Order::State::stopped; }));
    }
    SUBCASE("someone there can stop it") {
      SUBCASE("with the keys") {
        two.desk.node().close(true);
      }
      SUBCASE("in the settings") {
        allow(false);
      }
      CHECK(two.eventually([&] { return order().state == Order::State::stopped; }));
      two.laptop.node().run(two.desk.key(), {9}, {.command = "again"});
      two.world.run(5s);
      CHECK(two.desk.commands.size() == 1);
    }
    SUBCASE("or by removing the other computer") {
      two.desk.node().forget(two.laptop.key());
      CHECK(two.desk.commands.front()->isGone);
    }
  }
}

TEST_CASE("two people with an invitation allow each other one thing at a time") {
  Two two;
  session::Invitation invitation;
  CHECK(!two.desk.node().isExpecting());
  two.desk.node().invite({two.desk.address()}, 60s, [&](const auto& made) { invitation = made; });
  CHECK(two.desk.node().isExpecting());
  two.laptop.node().join(invitation);
  REQUIRE(two.eventually([&] { return two.areConnected(); }));

  const auto tryUse = [&](Machine& user, Machine& host) {
    CAPTURE(host.settings.name);
    user.node().use(host.key());
    REQUIRE(two.eventually([&] { return host.sees(user).wantsScreen; }));
    CHECK(host.sees(user).theirs == Access::allowed); // Which gives it nothing yet.
    CHECK(host.watching == 0);
    CHECK(!host.controlled);
    host.node().changeSettings(
        [&](Settings& settings) { settings.find(user.key())->may.screen = true; });
    CHECK(two.eventually([&] { return host.watching == 1 && host.sees(user).wantsInput; }));
    CHECK(!host.controlled);
    host.node().changeSettings([&](Settings& settings) {
      settings.find(user.key())->may.mouse = true;
      settings.find(user.key())->may.keys = true;
    });
    CHECK(two.eventually([&] { return host.controlled; }));
    user.node().stopUsing(host.key());
    CHECK(two.eventually([&] { return host.watching == 0 && !host.controlled; }));

    // Next time, they have to be let in again.
    user.node().use(host.key());
    REQUIRE(two.eventually([&] { return host.sees(user).theirs == Access::asked; }));
    CHECK(host.watching == 0);
    host.node().answer(user.key(), false);
    two.world.run(1s);
  };
  tryUse(two.laptop, two.desk);
  tryUse(two.desk, two.laptop);

  // And both find each other again.
  two.desk.crash();
  two.laptop.crash();
  two.desk.start();
  two.laptop.start();
  CHECK(two.desk.node().isExpecting());
  CHECK(two.eventually([&] { return two.areConnected(); }));
}
