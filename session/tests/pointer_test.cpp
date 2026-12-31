#include "../send.hpp"

#include <session/pointer_share.hpp>

#include <doctest/doctest.h>

namespace {

void tell(session::PointerGuest& guest, const bool isHidden, const std::uint32_t moves) {
  net::Bytes bytes;
  REQUIRE(kapb::encode(session::PointerAt{.screen = 1,
                                          .x = 0,
                                          .y = 0,
                                          .hidden = isHidden,
                                          .yours = true,
                                          .moves = moves,
                                          .who = ""},
                       bytes));
  REQUIRE(guest.on(bytes));
}

} // namespace

TEST_CASE("a pointer that typing hid can be seen as soon as we move it") {
  session::PointerGuest guest;
  tell(guest, false, 5);
  CHECK(!guest.seen(5)->isHidden);
  tell(guest, true, 5);
  CHECK(guest.seen(5)->isHidden);
  CHECK(!guest.seen(6)->isHidden); // The other computer does not know about that move yet.

  tell(guest, true, 6); // It does now, so a program there hides it.
  CHECK(guest.seen(6)->isHidden);
  CHECK(guest.seen(7)->isHidden);

  tell(guest, false, 7);
  tell(guest, true, 9);
  CHECK(!guest.seen(10)->isHidden);
}
