#include "schema.hpp"

#include <kapb/format.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <optional>
#include <set>

namespace kapb::compiler {
namespace {

struct Integer {
  std::string_view name;
  std::uint32_t size;
  std::uint64_t highest;
};
constexpr std::array kIntegers{
    Integer{"u8", 1, std::numeric_limits<std::uint8_t>::max()},
    Integer{"u16", 2, std::numeric_limits<std::uint16_t>::max()},
    Integer{"u32", 4, std::numeric_limits<std::uint32_t>::max()},
    Integer{"u64", 8, std::numeric_limits<std::uint64_t>::max()},
    Integer{"i16", 2, std::numeric_limits<std::int16_t>::max()},
    Integer{"i32", 4, std::numeric_limits<std::int32_t>::max()},
    Integer{"i64", 8, std::numeric_limits<std::int64_t>::max()},
};

const Integer* findInteger(const std::string_view name) {
  const auto* found = std::ranges::find(kIntegers, name, &Integer::name);
  return found == kIntegers.end() ? nullptr : found;
}

bool isLetter(const char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isDigit(const char c) {
  return c >= '0' && c <= '9';
}

class Parser {
public:
  explicit Parser(const std::string_view text) : text_{text} { advance(); }

  Schema schema() {
    Schema result;
    expect("schema");
    result.name = identifier("a schema name");
    expect("=");
    result.number = number<std::uint16_t>("a schema number");
    while (!token_.empty()) {
      const int line = line_;
      if (accept("enum")) {
        result.enums.push_back(enumeration());
      } else if (accept("struct")) {
        result.structs.push_back(structure(result));
      } else if (accept("message")) {
        result.messages.push_back(message(result));
        const auto same =
            std::ranges::count(result.messages, result.messages.back().number, &Message::number);
        if (same > 1) {
          throw SchemaError(line, "message number " +
                                      std::to_string(result.messages.back().number) +
                                      " is already used");
        }
      } else {
        fail("expected enum, struct or message");
      }
    }
    return result;
  }

private:
  // ---- tokens ----

  void advance() {
    skipSpaceAndComments();
    line_ = nextLine_;
    std::size_t length = 0;
    if (!text_.empty()) {
      length = 1;
      if (isLetter(text_[0]) || isDigit(text_[0])) {
        while (length < text_.size() && (isLetter(text_[length]) || isDigit(text_[length]))) {
          ++length;
        }
      }
    }
    token_ = text_.substr(0, length);
    text_.remove_prefix(length);
  }

  void skipSpaceAndComments() {
    while (!text_.empty()) {
      if (text_[0] == '#') {
        text_.remove_prefix(std::min(text_.find('\n'), text_.size()));
      } else if (text_[0] == '\n') {
        ++nextLine_;
        text_.remove_prefix(1);
      } else if (text_[0] == ' ' || text_[0] == '\r' || text_[0] == '\t') {
        text_.remove_prefix(1);
      } else {
        return;
      }
    }
  }

  [[noreturn]] void fail(const std::string& problem) const {
    const auto found = token_.empty() ? "the end of the file" : "'" + std::string{token_} + "'";
    throw SchemaError(line_, problem + ", found " + found);
  }

  bool accept(const std::string_view wanted) {
    if (token_ != wanted) {
      return false;
    }
    advance();
    return true;
  }

  void expect(const std::string_view wanted) {
    if (!accept(wanted)) {
      fail("expected '" + std::string{wanted} + "'");
    }
  }

  std::string identifier(const std::string& what) {
    if (token_.empty() || !isLetter(token_[0])) {
      fail("expected " + what);
    }
    const std::string result{token_};
    advance();
    return result;
  }

  template <typename T> T number(const std::string& what) {
    T result{};
    const auto* end = token_.data() + token_.size();
    const auto [last, error] = std::from_chars(token_.data(), end, result);
    if (token_.empty() || error != std::errc{} || last != end) {
      fail("expected " + what + " up to " + std::to_string(std::numeric_limits<T>::max()));
    }
    advance();
    return result;
  }

  std::uint32_t count(const std::string& what) {
    const int line = line_;
    const auto result = number<std::uint32_t>(what);
    if (result == 0) {
      throw SchemaError(line, what + " cannot be 0");
    }
    return result;
  }

  // ---- declarations ----

  std::string newTypeName() {
    const int line = line_;
    auto name = identifier("a name");
    if (!typeNames_.insert(name).second || findInteger(name) != nullptr) {
      throw SchemaError(line, "'" + name + "' is already defined");
    }
    return name;
  }

  Enum enumeration() {
    Enum result{.name = newTypeName(), .base = {}, .values = {}};
    expect(":");
    const auto* base = findInteger(token_);
    if (base == nullptr || base->name[0] != 'u') {
      fail("expected u8, u16, u32 or u64");
    }
    result.base = base->name;
    advance();
    expect("{");
    while (!accept("}")) {
      const int line = line_;
      Enum::Value value{.name = identifier("a value name"), .number = {}};
      expect("=");
      value.number = number<std::uint64_t>("a number");
      if (value.number > base->highest) {
        throw SchemaError(line, std::to_string(value.number) + " does not fit in " + result.base);
      }
      for (const auto& other : result.values) {
        if (other.name == value.name || other.number == value.number) {
          throw SchemaError(line, "'" + value.name + "' repeats '" + other.name + "'");
        }
      }
      result.values.push_back(std::move(value));
    }
    if (result.values.empty()) {
      throw SchemaError(line_, "enum " + result.name + " has no values");
    }
    return result;
  }

  Struct structure(const Schema& schema) {
    Struct result{.name = newTypeName(), .fields = {}, .size = {}};
    result.fields = fields(schema, result.size);
    if (result.fields.empty()) {
      throw SchemaError(line_, "struct " + result.name + " has no fields");
    }
    for (const auto& field : result.fields) {
      if (field.added) {
        throw SchemaError(field.line, "a struct cannot get new fields");
      }
      if (field.type.isVariable()) {
        throw SchemaError(field.line, "a struct always has the same size, so it cannot hold '" +
                                          field.name + "'");
      }
    }
    return result;
  }

  Message message(const Schema& schema) {
    Message result{.name = newTypeName(), .number = {}, .fields = {}, .size = {}};
    expect("=");
    result.number = number<std::uint16_t>("a message number");
    result.fields = fields(schema, result.size);
    return result;
  }

  std::vector<Field> fields(const Schema& schema, std::uint32_t& size) {
    std::vector<Field> result;
    expect("{");
    while (!accept("}")) {
      const int line = line_;
      const bool added = accept("added");
      Field field{.name = identifier("a field name"), .type = {}, .added = added, .line = line};
      if (!added && !result.empty() && result.back().added) {
        throw SchemaError(line, "'" + field.name + "' has to be added too, because it is after '" +
                                    result.back().name + "'");
      }
      expect(":");
      field.type = type(schema);
      if (std::ranges::find(result, field.name, &Field::name) != result.end()) {
        throw SchemaError(line, "'" + field.name + "' is already a field");
      }
      if (field.type.size > kLargestFixedPart - size) {
        throw SchemaError(line, "the fixed part is larger than " +
                                    std::to_string(kLargestFixedPart) + " bytes");
      }
      size += field.type.size;
      result.push_back(std::move(field));
    }
    return result;
  }

  Type type(const Schema& schema) {
    if (accept("string")) {
      return {.kind = Type::Kind::string, .name = {}, .count = limit(), .size = kLengthSize};
    }
    if (accept("bytes")) {
      return {.kind = Type::Kind::bytes, .name = {}, .count = limit(), .size = kLengthSize};
    }
    if (accept("list")) {
      expect("<");
      const auto found = std::ranges::find(schema.structs, token_, &Struct::name);
      if (found == schema.structs.end()) {
        fail("expected a struct defined above");
      }
      advance();
      expect(",");
      const auto most = count("the most it may hold");
      expect(">");
      return {.kind = Type::Kind::list, .name = found->name, .count = most, .size = kLengthSize};
    }
    auto element = single(schema);
    if (!accept("[")) {
      return element;
    }
    if (element.kind != Type::Kind::integer) {
      fail("only integers can be in an array");
    }
    const int line = line_;
    const auto length = count("an array length");
    expect("]");
    if (length > kLargestFixedPart / element.size) {
      throw SchemaError(line,
                        "the array is larger than " + std::to_string(kLargestFixedPart) + " bytes");
    }
    return {.kind = Type::Kind::array,
            .name = element.name,
            .count = length,
            .size = element.size * length};
  }

  Type single(const Schema& schema) {
    if (accept("bool")) {
      return {.kind = Type::Kind::boolean, .name = {}, .count = {}, .size = 1};
    }
    if (const auto* integer = findInteger(token_)) {
      advance();
      return {.kind = Type::Kind::integer,
              .name = std::string{integer->name},
              .count = {},
              .size = integer->size};
    }
    const auto found = std::ranges::find(schema.enums, token_, &Enum::name);
    if (found == schema.enums.end()) {
      fail("expected a type");
    }
    advance();
    return {.kind = Type::Kind::enumeration,
            .name = found->name,
            .count = {},
            .size = findInteger(found->base)->size};
  }

  std::uint32_t limit() {
    expect("<");
    const auto most = count("the most it may hold");
    expect(">");
    return most;
  }

  std::string_view text_;
  std::string_view token_;
  int nextLine_{1};
  int line_{1};
  std::set<std::string> typeNames_;
};

} // namespace

Schema parse(const std::string_view text) {
  return Parser{text}.schema();
}

} // namespace kapb::compiler
