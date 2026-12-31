#include "../hidden_pointer.hpp"

#include <desktop/permission.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>
#include <desktop/wifi.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>

TEST_CASE("the pointer has a shape") {
  const auto pointer = desktop::currentPointer();
  if (!pointer) {
    MESSAGE("there is no pointer here");
    return;
  }
  CHECK(pointer->pixels.size() == static_cast<std::size_t>(pointer->width * pointer->height));
  CHECK(pointer->left >= 0);
  CHECK(pointer->left < pointer->width);
  CHECK(pointer->top >= 0);
  CHECK(pointer->top < pointer->height);
  const auto [least, most] = std::ranges::minmax(pointer->pixels);
  if (most >> 24 == 0) {
    MESSAGE("the pointer is hidden, as while someone types");
    return;
  }
  // Some of it can be seen, and some of it is see-through.
  CHECK((least >> 24) == 0);
  CHECK((most >> 24) > 200);
  // Asking twice gives the same.
  CHECK(desktop::currentPointer() == pointer);
}

TEST_CASE("staying awake can start and end") {
  const desktop::StayAwake first{false};
  const desktop::StayAwake second{true};
}

// Changes the settings of whoever runs this, so only where nobody minds.
TEST_CASE("starting at login can be switched on and off" *
          doctest::skip(std::getenv("KAPC_TEST_INPUT") == nullptr)) {
  CHECK(!desktop::startsAtLogin());
  CHECK(desktop::setStartsAtLogin(true));
  CHECK(desktop::startsAtLogin());
  CHECK(desktop::setStartsAtLogin(false));
  CHECK(!desktop::startsAtLogin());
}

TEST_CASE("Wi-Fi has a band that exists, or there is none") {
  const auto wifi = desktop::currentWifi();
  if (!wifi) {
    MESSAGE("there is no Wi-Fi here");
    return;
  }
  CHECK((wifi->gigahertz == 2 || wifi->gigahertz == 5 || wifi->gigahertz == 6));
  CHECK(wifi->signal <= 0);
}

TEST_CASE("a pointer that typing hid is not hidden any more once it moved") {
  desktop::HiddenPointer pointer;
  CHECK(pointer.isHidden(true, 5, 5)); // Also if someone typed long before anyone looked.
  CHECK(!pointer.isHidden(true, 6, 5));
  CHECK(!pointer.isHidden(true, 7, 5));
  CHECK(!pointer.isHidden(false, 7, 5));
  CHECK(pointer.isHidden(true, 7, 5));
}
