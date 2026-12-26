#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace kapb::compiler {

struct Type {
  enum class Kind { integer, boolean, enumeration, array, string, bytes, list };

  Kind kind{};
  // The integer type, the enum, the struct in a list, or the element of an array.
  std::string name;
  // Elements in an array. The most a string, bytes or list may hold.
  std::uint32_t count{};
  // Bytes in the fixed part of a message. Strings, bytes and lists keep their length there.
  std::uint32_t size{};

  [[nodiscard]] bool isVariable() const {
    return kind == Kind::string || kind == Kind::bytes || kind == Kind::list;
  }
  bool operator==(const Type&) const = default;
};

struct Field {
  std::string name;
  Type type;
  // Older versions of the message end before this field.
  bool added{};
  int line{};
};

struct Enum {
  struct Value {
    std::string name;
    std::uint64_t number{};
  };

  std::string name;
  std::string base;
  std::vector<Value> values;
};

// Always the same size, so a list of them needs no positions.
struct Struct {
  std::string name;
  std::vector<Field> fields;
  std::uint32_t size{};
};

struct Message {
  std::string name;
  std::uint16_t number{};
  std::vector<Field> fields;
  std::uint32_t size{};
};

struct Schema {
  std::string name;
  std::uint16_t number{};
  std::vector<Enum> enums;
  std::vector<Struct> structs;
  std::vector<Message> messages;
};

class SchemaError : public std::runtime_error {
public:
  SchemaError(const int at, const std::string& problem)
      : std::runtime_error("line " + std::to_string(at) + ": " + problem), line{at} {}

  int line;
};

// Throws SchemaError at the first problem.
[[nodiscard]] Schema parse(std::string_view text);

} // namespace kapb::compiler
