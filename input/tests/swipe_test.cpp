#include <input/swipe.hpp>

#include <doctest/doctest.h>

using input::Swipe;
using Phase = input::SwipeMove::Phase;

TEST_CASE("a swipe counts once, as soon as it is clear where it goes") {
  input::SwipeReader reader;
  CHECK(!reader.read({Phase::change, true, 1})); // Its start was before anyone looked.
  CHECK(!reader.read({Phase::begin, true, 0}));
  CHECK(!reader.read({Phase::change, true, 0.05}));
  CHECK(reader.read({Phase::change, true, 0.2}) == Swipe::up);
  CHECK(!reader.read({Phase::change, true, 0.6}));
  CHECK(!reader.read({Phase::end, true, 1}));

  CHECK(!reader.read({Phase::begin, false, 0}));
  CHECK(reader.read({Phase::end, false, -0.3}) == Swipe::left); // A quick one.
}

TEST_CASE("each system has its own shortcut for a swipe") {
  CHECK(input::shortcutFor(Swipe::up, "macOS 27.3") == std::vector<input::Key>{0x700E0, 0x70052});
  CHECK(input::shortcutFor(Swipe::right, "Windows 11 build 26100") ==
        std::vector<input::Key>{0x700E0, 0x700E3, 0x7004F});
  CHECK(input::shortcutFor(Swipe::up, "Debian 13").empty());
}

TEST_CASE("a swipe that someone takes back goes back") {
  const auto isMeant = [](const double way, const double speed) {
    return input::SwipeMove{.phase = Phase::end, .way = way, .speed = speed}.isMeant();
  };
  CHECK(isMeant(0.3, 0));
  CHECK(isMeant(-0.3, -2));
  CHECK(isMeant(0.05, 2)); // Short and quick.
  CHECK(!isMeant(0.05, 0));
  CHECK(!isMeant(0.3, -5));
  CHECK(!isMeant(0, 0)); // The connection was lost.
}
