#include <input/keys.hpp>

#include <doctest/doctest.h>

TEST_CASE("every key of this system leads back to itself") {
  int known = 0;
  for (input::Key key = input::kFirstKey; key <= input::kLastModifier; ++key) {
    if (const auto code = input::toCode(key)) {
      CAPTURE(key);
      CHECK(input::toKey(*code) == key);
      ++known;
    }
  }
  // A keyboard with a number pad has 104 or 105.
  CHECK(known > 100);
}

TEST_CASE("keys that nobody has") {
  CHECK(!input::toCode(0));
  CHECK(!input::toCode(0x700FF));
  CHECK(!input::toKey(-1));
  CHECK(!input::toKey(100'000));
}
