#include <control.hpp>

#include <doctest/doctest.h>

#include <initializer_list>

namespace {

android::Control phone() {
  android::Control control;
  control.resize({.width = 1000, .height = 2000});
  control.setDensity(2);
  return control;
}

android::Bytes bytes(const std::initializer_list<int> numbers) {
  android::Bytes result;
  for (const auto each : numbers) {
    result.push_back(static_cast<std::byte>(each));
  }
  return result;
}

// A finger, at 500 and 1000 of 1000 and 2000.
android::Bytes finger(const int what, const int pressure) {
  return bytes({2,        what,     0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE, 0,
                0,        1,        0xF4, 0,    0,    3,    0xE8, 3,    0xE8, 7,    0xD0,
                pressure, pressure, 0,    0,    0,    0,    0,    0,    0,    0});
}

} // namespace

TEST_CASE("the mouse is a finger on an Android phone once it is pressed") {
  auto control = phone();
  CHECK(control.read("move 0.5 0.5").empty());
  CHECK(control.read("press down") == finger(0, 0xFF));
  CHECK(control.read("move 0.5 0.5") == finger(2, 0xFF));
  CHECK(control.read("press up") == finger(1, 0));
  CHECK(control.read("press up").empty());
}

TEST_CASE("the wheel of Android counts up, and our pages go down") {
  auto control = phone();
  // 2000 pixels are 1000 units of its apps, so 0.064 of them is one step of 64.
  const auto message = control.read("scroll 0 0.064");
  REQUIRE(message.size() == 21);
  const auto down = std::to_integer<int>(message[15]) << 8 | std::to_integer<int>(message[16]);
  CHECK(static_cast<std::int16_t>(down) == -0x7FF);
}

TEST_CASE("keys are those of a USB keyboard that is plugged in") {
  auto control = phone();
  CHECK(control.read("key 225 down") == bytes({13, 0, 1, 0, 8, 2, 0, 0, 0, 0, 0, 0, 0}));
  CHECK(control.read("key 4 down") == bytes({13, 0, 1, 0, 8, 2, 0, 4, 0, 0, 0, 0, 0}));
  CHECK(control.read("key 4 down").empty());
  CHECK(control.read("key 225 up") == bytes({13, 0, 1, 0, 8, 0, 0, 4, 0, 0, 0, 0, 0}));
  CHECK(control.read("key 4 up") == bytes({13, 0, 1, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0}));
}

TEST_CASE("text without keys of its own is pasted") {
  auto control = phone();
  CHECK(control.read("write a\\nb") == bytes({1, 0, 0, 0, 3, 'a', '\n', 'b'}));
  CHECK(control.read("write \xC3\xA9") ==
        bytes({9, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0xC3, 0xA9}));
}

TEST_CASE("what makes no sense does nothing, and nothing stays down") {
  auto control = phone();
  for (const auto* const line : {"", "move", "move a b", "scroll 1", "pinch nan", "key 9999 down",
                                 "key -1 down", "places 1.2.3.4"}) {
    CHECK(control.read(line).empty());
  }
  CHECK(control.letGo().empty());
  CHECK_FALSE(control.read("pinch 0.1").empty());
  CHECK(control.letGo().size() == 2 * 32);
  CHECK(control.letGo().empty());
}
