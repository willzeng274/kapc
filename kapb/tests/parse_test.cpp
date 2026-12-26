#include "schema.hpp"

#include <doctest/doctest.h>

#include <string>

using kapb::compiler::parse;
using kapb::compiler::SchemaError;
using Kind = kapb::compiler::Type::Kind;

TEST_CASE("a schema with every kind of field") {
  const auto schema = parse(R"(
    # What two computers say to each other first.
    schema hello = 7

    enum System : u8 { macos = 1 windows = 2 linux = 3 }

    struct Screen { width: u32 height: u32 }

    message Hello = 2 {
      system: System
      ready: bool
      key: u8[32]
      name: string<255>
      icon: bytes<4096>
      screens: list<Screen, 16>
    }
  )");

  CHECK(schema.name == "hello");
  CHECK(schema.number == 7);
  REQUIRE(schema.enums.size() == 1);
  CHECK(schema.enums[0].values.size() == 3);
  REQUIRE(schema.structs.size() == 1);
  CHECK(schema.structs[0].size == 8);

  REQUIRE(schema.messages.size() == 1);
  const auto& hello = schema.messages[0];
  CHECK(hello.number == 2);
  REQUIRE(hello.fields.size() == 6);
  CHECK(hello.fields[0].type.kind == Kind::enumeration);
  CHECK(hello.fields[2].type.kind == Kind::array);
  CHECK(hello.fields[2].type.size == 32);
  CHECK(hello.fields[3].type.count == 255);
  CHECK(hello.fields[5].type.name == "Screen");
  // One enum, one bool, the key, and three lengths.
  CHECK(hello.size == 1 + 1 + 32 + 3 * 4);
}

TEST_CASE("mistakes are reported on the line they are on") {
  struct Mistake {
    const char* name;
    std::string body;
    int line;
  };
  const Mistake mistakes[]{
      {"unknown type", "message A = 1 {\n x: float\n}", 3},
      {"type used before it is defined", "message A = 1 {\n x: B\n}\nenum B : u8 { a = 1 }", 3},
      {"field named twice", "message A = 1 {\n x: u8\n x: u8\n}", 4},
      {"message number used twice", "message A = 1 { }\nmessage B = 1 { }", 3},
      {"name used twice", "message A = 1 { }\nstruct A { x: u8 }", 3},
      {"name of a built-in type", "struct u8 { x: u8 }", 2},
      {"enum value too large", "enum A : u8 {\n a = 256\n}", 3},
      {"enum number used twice", "enum A : u8 {\n a = 1\n b = 1\n}", 4},
      {"enum with a signed base", "enum A : i32 { a = 1 }", 2},
      {"empty enum", "enum A : u8 { }", 2},
      {"empty struct", "struct A { }", 2},
      {"string in a struct", "struct A {\n x: string<8>\n}", 3},
      {"string without a limit", "message A = 1 {\n x: string\n}", 4},
      {"limit of zero", "message A = 1 {\n x: bytes<0>\n}", 3},
      {"number too large for the wire", "message A = 65536 { }", 2},
      {"fixed part too large", "message A = 1 {\n x: u8[65535]\n y: u8\n}", 4},
      {"array too large", "message A = 1 {\n x: u64[536870912]\n}", 3},
      {"array of booleans", "message A = 1 {\n x: bool[2]\n}", 3},
      {"required field after an added one", "message A = 1 {\n added x: u8\n y: u8\n}", 4},
      {"field added to a struct", "struct A {\n added x: u8\n}", 3},
      {"file ends early", "message A = 1 {\n x: u8", 3},
  };
  for (const auto& mistake : mistakes) {
    CAPTURE(mistake.name);
    int line = 0;
    try {
      static_cast<void>(parse("schema test = 1\n" + mistake.body));
    } catch (const SchemaError& error) {
      line = error.line;
    }
    CHECK(line == mistake.line);
  }
}
