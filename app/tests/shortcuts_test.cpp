#include "shortcuts.hpp"

#include <doctest/doctest.h>

#include <random>
#include <vector>

using app::Action;
using app::Keyboard;
using app::Modifier;
using input::Key;

namespace {

constexpr Key kControl = 0x700E0;
constexpr Key kOption = 0x700E2;
constexpr Key kRightCommand = 0x700E7;
constexpr Key kEscape = 0x70029;
constexpr Key kQ = 0x70014;

struct Test {
  std::set<Key> there; // What is down on the other computer.
  std::vector<Action> actions;
  Keyboard keyboard{[this](const Key key, const bool down) {
                      if (down) {
                        there.insert(key);
                      } else {
                        CHECK(there.erase(key) == 1);
                      }
                    },
                    [this](const Action action) { actions.push_back(action); }};

  void press(const std::initializer_list<Key> keys, const bool down = true) {
    for (const auto key : keys) {
      keyboard.press(key, down);
    }
  }
};

} // namespace

TEST_CASE("a shortcut is for this computer, and other keys are for the other one") {
  Test test;
  test.press({kQ});
  CHECK(test.there == std::set{kQ});
  test.press({kQ}, false);
  CHECK(test.there.empty());

  test.press({kControl, kOption, kRightCommand, kEscape});
  CHECK(test.actions == std::vector{Action::control});
  CHECK(!test.there.contains(kEscape));
  test.press({kEscape}); // It repeats while it is down.
  test.press({kEscape}, false);
  CHECK(test.actions.size() == 1);
  test.press({kControl, kOption, kRightCommand}, false);
  CHECK(test.there.empty());

  // With one more or one less it is another one.
  test.press({kControl, kOption, kEscape});
  CHECK(test.there.contains(kEscape));
  CHECK(test.actions.size() == 1);
}

TEST_CASE("nothing stays down on the other computer") {
  std::mt19937 random{1};
  const std::vector<Key> keys{kControl, kOption, kRightCommand, kEscape, kQ, 0x70004, 0x700E4};
  for (int round = 0; round < 200; ++round) {
    CAPTURE(round);
    Test test;
    std::set<Key> here;
    for (int step = 0; step < 40; ++step) {
      const auto key = keys[random() % keys.size()];
      const bool down = random() % 2 == 0;
      down ? static_cast<void>(here.insert(key)) : static_cast<void>(here.erase(key));
      test.press({key}, down);
      for (const auto each : test.there) {
        REQUIRE(here.contains(each));
      }
    }
    test.keyboard.releaseAll();
    CHECK(test.there.empty());
    // Whatever is let go afterwards was not pressed there.
    for (const auto key : here) {
      test.press({key}, false);
    }
    CHECK(test.there.empty());
  }
}

TEST_CASE("a shortcut needs a modifier, and only one action can have it") {
  const auto shortcuts = app::defaultShortcuts();
  for (std::size_t action = 0; action < app::kActions; ++action) {
    CHECK(canUse(shortcuts, static_cast<Action>(action), shortcuts[action]));
  }
  CHECK(!canUse(shortcuts, Action::end, shortcuts[0]));
  CHECK(!canUse(shortcuts, Action::end, {kQ, 0}));
  CHECK(!canUse(shortcuts, Action::end, {kQ, static_cast<app::Modifiers>(Modifier::shift)}));
  CHECK(!canUse(shortcuts, Action::end, {kControl, Modifier::option | Modifier::command}));
  CHECK(canUse(shortcuts, Action::end, {kQ, Modifier::shift | Modifier::command}));

  Test test;
  auto changed = shortcuts;
  changed[static_cast<std::size_t>(Action::control)] = {kQ, Modifier::shift | Modifier::control};
  test.keyboard.setShortcuts(changed);
  test.press({kControl, 0x700E1, kQ});
  CHECK(test.actions == std::vector{Action::control});
}
