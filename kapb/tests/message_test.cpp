#include <hello.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace hello;

using Bytes = std::vector<std::byte>;

Bytes bytes(const std::initializer_list<int> values) {
  Bytes result;
  for (const int value : values) {
    result.push_back(static_cast<std::byte>(value));
  }
  return result;
}

const std::array kScreens{Screen{1920, 1080}, Screen{800, 600}};
const Bytes kIcon = bytes({9, 8, 7});

Hello example() {
  return {.system = System::windows,
          .ready = true,
          .key = {5, 6},
          .name = "hé",
          .icon = kIcon,
          .screens = kScreens};
}

// clang-format off
const Bytes kExample = bytes({
    7, 0, 2, 0, 16, 0,                   // schema 7, message 2, 16 bytes in the fixed part
    2, 1, 5, 6,                          // system, ready, key
    3, 0, 0, 0, 3, 0, 0, 0, 2, 0, 0, 0,  // lengths of name, icon and screens
    'h', 0xC3, 0xA9,                     // name
    9, 8, 7,                             // icon
    0x80, 7, 0x38, 4, 0x20, 3, 0x58, 2,  // screens
});
// clang-format on

} // namespace

TEST_CASE("a message has exactly these bytes") {
  Bytes out;
  REQUIRE(kapb::encode(example(), out));
  CHECK(out == kExample);
}

TEST_CASE("a message comes back as it was sent") {
  const auto hello = kapb::decode<Hello>(kExample);
  REQUIRE(hello);
  CHECK(hello->system == System::windows);
  CHECK(hello->ready);
  CHECK(hello->key == std::array<std::uint8_t, 2>{5, 6});
  CHECK(hello->name == "hé");
  CHECK(std::ranges::equal(hello->icon, kIcon));
  CHECK(std::ranges::equal(hello->screens, kScreens));

  Bytes again;
  REQUIRE(kapb::encode(*hello, again));
  CHECK(again == kExample);
}

TEST_CASE("a message can be empty") {
  Bytes out;
  REQUIRE(kapb::encode(Bye{}, out));
  CHECK(out == bytes({7, 0, 3, 0, 0, 0}));
  CHECK(kapb::decode<Bye>(out));
}

TEST_CASE("the largest size covers a full message") {
  const std::array<Screen, 3> screens{};
  const Bytes icon(4);
  auto full = example();
  full.name = "12345678";
  full.icon = icon;
  full.screens = screens;
  Bytes out;
  REQUIRE(kapb::encode(full, out));
  CHECK(out.size() == Hello::kLargestSize);
}

TEST_CASE("a message says what it is") {
  CHECK(kapb::identify(kExample) == kapb::Identity{.schema = 7, .message = 2});
  CHECK(!kapb::identify(bytes({7, 0, 2})));
}

TEST_CASE("a message that breaks the schema cannot be sent") {
  Bytes out = kExample;
  auto hello = example();

  SUBCASE("string too long") {
    hello.name = "123456789";
  }
  SUBCASE("string that is not UTF-8") {
    hello.name = "\xFF";
  }
  SUBCASE("enum that was never set") {
    hello.system = {};
  }
  const std::array<Screen, 4> many{};
  SUBCASE("list too long") {
    hello.screens = many;
  }

  CHECK(!kapb::encode(hello, out));
  CHECK(out.empty());
}

TEST_CASE("damaged messages are refused") {
  auto damaged = kExample;
  const auto set = [&](const std::size_t at, const int value) {
    damaged[at] = static_cast<std::byte>(value);
  };

  SUBCASE("another schema") {
    set(0, 8);
  }
  SUBCASE("another message") {
    set(2, 3);
  }
  SUBCASE("fixed part larger than the message") {
    set(5, 1);
  }
  SUBCASE("fixed part that ends inside a field") {
    set(4, 15);
  }
  SUBCASE("unknown enum value") {
    set(6, 3);
  }
  SUBCASE("boolean that is neither 0 nor 1") {
    set(7, 2);
  }
  SUBCASE("string longer than its limit") {
    set(10, 9);
  }
  SUBCASE("string that is not UTF-8") {
    set(23, 'a');
  }
  SUBCASE("list longer than the message") {
    set(18, 3);
  }
  SUBCASE("list shorter than the message") {
    set(18, 1);
  }
  SUBCASE("extra byte at the end") {
    damaged.push_back(std::byte{0});
  }

  CHECK(!kapb::decode<Hello>(damaged));
}

TEST_CASE("every shortened message is refused") {
  for (std::size_t size = 0; size < kExample.size(); ++size) {
    CHECK(!kapb::decode<Hello>(std::span{kExample}.first(size)));
  }
}

TEST_CASE("UTF-8") {
  for (const auto* text : {"", "a", "\xC2\x80", "\xE0\xA0\x80", "\xED\x9F\xBF", "\xEF\xBF\xBF",
                           "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"}) {
    CHECK(kapb::isUtf8(text));
  }
  for (const auto* text : {"\x80", "\xC1\xBF", "\xC2", "\xE0\x9F\xBF", "\xE1\x80", "\xED\xA0\x80",
                           "\xF0\x8F\xBF\xBF", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80"}) {
    CHECK(!kapb::isUtf8(text));
  }
}
