#include <keys.hpp>

#include <doctest/doctest.h>

using agent::toKeys;
using Keys = std::vector<input::Key>;

TEST_CASE("keys are read as people write them") {
  CHECK(toKeys("a") == Keys{0x70004});
  CHECK(toKeys("0") == Keys{0x70027});
  CHECK(toKeys("Enter") == Keys{0x70028});
  CHECK(toKeys("cmd+shift+T") == Keys{0x700E3, 0x700E1, 0x70017});
  CHECK(toKeys("ctrl + alt + delete") == Keys{0x700E0, 0x700E2, 0x7004C});
  CHECK(toKeys("f12") == Keys{0x70045});
  CHECK(toKeys("cmd+/") == Keys{0x700E3, 0x70038});
}

TEST_CASE("anything else is not taken for keys") {
  for (const auto* const wrong : {"", "+", "cmd+", "hello", "cmd+hello", "f0", "f13", "fx"}) {
    CHECK(!toKeys(wrong));
  }
}
