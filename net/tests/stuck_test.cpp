#include <stuck.hpp>

#include <doctest/doctest.h>

using namespace std::chrono_literals;

TEST_CASE("a socket without room for a moment is fine, and one without for long is stuck") {
  net::Stuck stuck;
  const auto start = net::Clock::now();
  CHECK(!stuck.is(start + 1h)); // Nothing was sent.
  stuck.hadNoRoom(start);
  CHECK(!stuck.is(start + 100ms));
  stuck.sent(); // A burst.
  stuck.hadNoRoom(start + 3s);
  CHECK(!stuck.is(start + 4s));
  stuck.hadNoRoom(start + 5s);
  CHECK(stuck.is(start + 5s));
}
