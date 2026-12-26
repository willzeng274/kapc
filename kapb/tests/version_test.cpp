#include "compare.hpp"
#include "schema.hpp"

#include <hello.hpp>
#include <hello_next.hpp>

#include <doctest/doctest.h>

#include <array>
#include <string>
#include <vector>

using kapb::compiler::findBreakingChanges;
using kapb::compiler::parse;

TEST_CASE("a newer computer reads a message from an older one") {
  const std::array screens{hello::Screen{.width = 1920, .height = 1080}};
  std::vector<std::byte> out;
  REQUIRE(kapb::encode(
      hello::Hello{.system = hello::System::macos, .name = "old", .screens = screens}, out));

  const auto received = kapb::decode<hello_next::Hello>(out);
  REQUIRE(received);
  CHECK(received->system == hello_next::System::macos);
  CHECK(received->name == "old");
  CHECK(received->screens[0].width == 1920);
  CHECK(!received->battery);
  CHECK(!received->owner);
}

TEST_CASE("an older computer reads a message from a newer one") {
  std::vector<std::byte> out;
  auto message = hello_next::Hello{
      .system = hello_next::System::windows, .name = "new", .battery = 80, .owner = "someone"};
  REQUIRE(kapb::encode(message, out));

  const auto received = kapb::decode<hello::Hello>(out);
  REQUIRE(received);
  CHECK(received->system == hello::System::windows);
  CHECK(received->name == "new");

  // It cannot know what a new enum value means.
  message.system = hello_next::System::linux;
  REQUIRE(kapb::encode(message, out));
  CHECK(!kapb::decode<hello::Hello>(out));
}

TEST_CASE("a message that ends anywhere else is refused") {
  std::vector<std::byte> out;
  REQUIRE(kapb::encode(
      hello_next::Hello{.system = hello_next::System::macos, .battery = 80, .owner = ""}, out));
  // Only the ends of these versions are valid: before battery, before owner, and complete.
  for (std::uint16_t fixedSize = 0; fixedSize <= hello_next::Hello::kFixedSize; ++fixedSize) {
    auto cut = out;
    kapb::store(cut.data() + kapb::kFixedSizeOffset, fixedSize);
    cut.resize(kapb::kHeaderSize + fixedSize);
    CAPTURE(fixedSize);
    CHECK(kapb::decode<hello_next::Hello>(cut).has_value() ==
          (fixedSize == 16 || fixedSize == 17 || fixedSize == 21));
  }
}

TEST_CASE("a new field has to be set before sending") {
  std::vector<std::byte> out;
  CHECK(!kapb::encode(hello_next::Hello{.system = hello_next::System::macos}, out));
}

TEST_CASE("changes that older computers survive") {
  const auto before = parse(R"(schema a = 1
    enum E : u8 { x = 1 }
    message M = 1 { e: E })");
  const auto after = parse(R"(schema a = 1
    enum E : u8 { x = 1 y = 2 }
    message M = 1 { e: E added s: string<8> }
    message N = 2 { })");
  CHECK(findBreakingChanges(before, after).empty());
}

TEST_CASE("changes that break older computers") {
  const std::string before = "schema a = 1\n"
                             "enum E : u8 { x = 1 y = 2 }\n"
                             "struct S { a: u8 b: u8 }\n"
                             "message M = 1 { a: u8 b: u8 name: string<8> }\n";
  struct Change {
    const char* what;
    std::string from;
    std::string to;
  };
  const Change changes[]{
      {"schema number", "schema a = 1", "schema a = 2"},
      {"enum size", "E : u8", "E : u16"},
      {"enum value removed", "x = 1 y", "y"},
      {"enum value renumbered", "y = 2", "y = 3"},
      {"enum removed", "enum E", "enum F"},
      {"struct field added", "a: u8 b: u8 }\nmessage", "a: u8 b: u8 c: u8 }\nmessage"},
      {"struct removed", "struct S", "struct T"},
      {"message field removed", "b: u8 name", "name"},
      {"message field added in the middle", "b: u8 name", "b: u8 c: u8 name"},
      {"message field added without saying so", "name: string<8>", "name: string<8> c: u8"},
      {"message field turned into an added one", "name: ", "added name: "},
      {"field type", "b: u8 name", "b: u16 name"},
      {"string limit", "string<8>", "string<9>"},
      {"message number", "M = 1", "M = 2"},
      {"message removed", "message M", "message N"},
  };
  for (const auto& change : changes) {
    CAPTURE(change.what);
    auto after = before;
    const auto at = after.find(change.from);
    REQUIRE(at != std::string::npos);
    after.replace(at, change.from.size(), change.to);
    CHECK(findBreakingChanges(parse(before), parse(after)).size() == 1);
  }
}
