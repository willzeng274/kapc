#include <session/courtesy.hpp>

#include <doctest/doctest.h>

using namespace std::chrono_literals;
using session::Courtesy;

namespace {

// A person at a computer, in a time that a test makes pass.
struct Desk {
  net::Time now{net::Time{} + 10h};
  net::Time moved{now - 1h};
  net::Time pressed{now - 1h};
  std::uint32_t front{1};
  Courtesy courtesy{[this] {
    const auto since = [this](const net::Time at) {
      return std::chrono::duration_cast<std::chrono::milliseconds>(now - at);
    };
    return desktop::LastInput{
        .sinceMove = since(moved), .sincePress = since(pressed), .front = front};
  }};

  void pass(const std::chrono::milliseconds time) {
    for (const auto end = now + time; now < end;) {
      now += 50ms;
      courtesy.update(now);
    }
  }
  void press(const std::uint32_t window) {
    front = window;
    pressed = now;
    pass(200ms);
  }
};

constexpr std::uint32_t kProgram = 7; // The window that the program uses.

} // namespace

TEST_CASE("a person goes on in other windows, and the program in its own") {
  Desk desk;
  CHECK(desk.courtesy.mayUse(kProgram, desk.now));
  for (int time = 0; time < 20; ++time) {
    desk.press(1);
    desk.moved = desk.now;
    CHECK(desk.courtesy.mayUse(kProgram, desk.now));
  }
}

TEST_CASE("whoever steps into its window has it until they are away or give it back") {
  Desk desk;
  CHECK(desk.courtesy.mayUse(kProgram, desk.now));
  desk.press(kProgram);
  CHECK(desk.courtesy.isYielding());
  CHECK(!desk.courtesy.mayUse(kProgram, desk.now));
  CHECK(!desk.courtesy.mayUse(8, desk.now)); // It does not sneak into the next one.

  SUBCASE("they say so") {
    desk.courtesy.goOn(desk.now);
    desk.pass(1s);
    CHECK(desk.courtesy.mayUse(kProgram, desk.now));
    desk.pass(1s);
    desk.press(kProgram); // And can do it again.
    CHECK(!desk.courtesy.mayUse(kProgram, desk.now));
  }
  SUBCASE("they go on somewhere else") {
    for (int second = 0; second < 62; ++second) {
      desk.pass(1s);
      desk.press(1);
      if (second < 50) {
        CHECK(desk.courtesy.isYielding());
      }
    }
    CHECK(!desk.courtesy.isYielding());
  }
  SUBCASE("they are away") {
    desk.pass(50s);
    CHECK(desk.courtesy.isYielding());
    desk.moved = desk.now; // Still reading.
    desk.pass(50s);
    CHECK(desk.courtesy.isYielding());
    desk.pass(15s);
    CHECK(!desk.courtesy.isYielding());
    CHECK(desk.courtesy.mayUse(kProgram, desk.now));
  }
}

TEST_CASE("the program does not start in a window that someone just typed in") {
  Desk desk;
  desk.press(kProgram);
  desk.pass(1s);
  CHECK(!desk.courtesy.mayUse(kProgram, desk.now));
  Desk later;
  later.press(kProgram);
  later.pass(5s);
  CHECK(later.courtesy.mayUse(kProgram, later.now));
}

TEST_CASE("with the mouse of the person, every use of it counts, but not its own") {
  Desk desk;
  const auto click = [&] { // As the system counts it, a little later.
    CHECK(desk.courtesy.mayUse(std::nullopt, desk.now));
    desk.courtesy.used(desk.now);
    desk.now += 20ms;
    desk.moved = desk.pressed = desk.now;
    desk.pass(500ms);
  };
  for (int time = 0; time < 20; ++time) {
    click();
  }
  CHECK(!desk.courtesy.isYielding());
  desk.moved = desk.now;
  desk.pass(200ms);
  CHECK(!desk.courtesy.mayUse(std::nullopt, desk.now));
}

TEST_CASE("a program that is done holds up nobody, and nobody has to give anything back") {
  Desk desk;
  CHECK(desk.courtesy.mayUse(kProgram, desk.now));
  desk.pass(20s);
  desk.press(kProgram);
  CHECK(!desk.courtesy.isYielding());
}

TEST_CASE("a system that says nothing leaves it to the person to say so") {
  Courtesy courtesy{[] { return std::nullopt; }};
  net::Time now{net::Time{} + 1h};
  CHECK(courtesy.mayUse(kProgram, now));
  courtesy.yield(now);
  CHECK(!courtesy.mayUse(kProgram, now));
  now += 59s;
  courtesy.update(now);
  CHECK(courtesy.isYielding());
  now += 2s;
  courtesy.update(now);
  CHECK(!courtesy.isYielding());
}
