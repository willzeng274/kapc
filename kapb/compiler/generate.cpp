#include "generate.hpp"

#include <kapb/format.hpp>

#include <sstream>

namespace kapb::compiler {
namespace {

// i32 is std::int32_t.
std::string integerType(const std::string& name) {
  return (name[0] == 'u' ? "std::uint" : "std::int") + name.substr(1) + "_t";
}

std::string cppType(const Type& type) {
  switch (type.kind) {
  case Type::Kind::integer:
    return integerType(type.name);
  case Type::Kind::boolean:
    return "bool";
  case Type::Kind::enumeration:
    return type.name;
  case Type::Kind::array:
    return "std::array<" + integerType(type.name) + ", " + std::to_string(type.count) + ">";
  case Type::Kind::string:
    return "std::string_view";
  case Type::Kind::bytes:
    return "std::span<const std::byte>";
  case Type::Kind::list:
    return "kapb::List<" + type.name + ">";
  }
  return {};
}

void writeEnum(std::ostream& out, const Enum& item) {
  out << "enum class " << item.name << " : " << integerType(item.base) << " {\n";
  for (const auto& value : item.values) {
    out << "  " << value.name << " = " << value.number << ",\n";
  }
  out << "};\n\n"
      << "[[nodiscard]] constexpr bool isKnown(const " << item.name << " value) {\n"
      << "  switch (value) {\n";
  for (const auto& value : item.values) {
    out << "  case " << item.name << "::" << value.name << ":\n";
  }
  out << "    return true;\n"
      << "  }\n"
      << "  return false;\n"
      << "}\n\n";
}

void writeFields(std::ostream& out, const std::vector<Field>& fields) {
  for (const auto& field : fields) {
    const auto type = cppType(field.type);
    out << "  " << (field.added ? "std::optional<" + type + ">" : type) << " " << field.name
        << "{};\n";
  }
  out << "\n";
}

void writeVisit(std::ostream& out, const std::vector<Field>& fields) {
  if (fields.empty()) {
    out << "  template <typename Self, typename Visitor> static bool visit(Self&, Visitor&) {\n"
        << "    return true;\n"
        << "  }\n";
    return;
  }
  out << "  template <typename Self, typename Visitor>\n"
      << "  static bool visit(Self& self, Visitor& visitor) {\n"
      << "    return ";
  const char* separator = "";
  for (const auto& field : fields) {
    out << separator << "visitor(self." << field.name;
    if (field.type.isVariable()) {
      out << ", " << field.type.count << "U";
    }
    out << ")";
    separator = " &&\n           ";
  }
  out << ";\n  }\n";
}

void writeStruct(std::ostream& out, const Struct& item) {
  out << "struct " << item.name << " {\n";
  writeFields(out, item.fields);
  out << "  static constexpr std::size_t kSize = " << item.size << ";\n";
  writeVisit(out, item.fields);
  out << "  bool operator==(const " << item.name << "&) const = default;\n"
      << "};\n\n";
}

std::uint64_t largestSize(const Schema& schema, const Message& message) {
  std::uint64_t size = kHeaderSize + message.size;
  for (const auto& field : message.fields) {
    if (!field.type.isVariable()) {
      continue;
    }
    std::uint64_t element = 1;
    for (const auto& item : schema.structs) {
      if (field.type.kind == Type::Kind::list && item.name == field.type.name) {
        element = item.size;
      }
    }
    size += element * field.type.count;
  }
  return size;
}

void writeMessage(std::ostream& out, const Schema& schema, const Message& message) {
  out << "struct " << message.name << " {\n";
  writeFields(out, message.fields);
  out << "  static constexpr kapb::Identity kIdentity{.schema = " << schema.number
      << ", .message = " << message.number << "};\n"
      << "  static constexpr std::size_t kFixedSize = " << message.size << ";\n"
      << "  // With every string, bytes and list full.\n"
      << "  static constexpr std::uint64_t kLargestSize = " << largestSize(schema, message)
      << ";\n";
  writeVisit(out, message.fields);
  out << "};\n\n";
}

} // namespace

std::string generate(const Schema& schema) {
  std::ostringstream out;
  out << "// Made by kapb from a schema. Change the schema instead.\n"
      << "#pragma once\n\n"
      << "#include <kapb/message.hpp>\n\n"
      << "namespace " << schema.name << " {\n\n";
  for (const auto& item : schema.enums) {
    writeEnum(out, item);
  }
  for (const auto& item : schema.structs) {
    writeStruct(out, item);
  }
  for (const auto& message : schema.messages) {
    writeMessage(out, schema, message);
  }
  out << "} // namespace " << schema.name << "\n";
  return out.str();
}

} // namespace kapb::compiler
