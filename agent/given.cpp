#include "given.hpp"

#include "devices.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <cmath>
#include <string_view>
#include <utility>

namespace agent {

using nlohmann::json;

std::string textIn(const json& given, const char* const name) {
  const auto found = given.find(name);
  if (found == given.end() || !found->is_string()) {
    throw Problem{std::string{name} + " is missing, or is not a text."};
  }
  return found->get<std::string>();
}

std::int64_t numberIn(const json& given, const char* const name, const std::int64_t otherwise) {
  const auto found = given.find(name);
  if (found == given.end() || found->is_null()) {
    return otherwise;
  }
  // Some models write 10.0. Up to here, every whole number has a double of its own.
  constexpr double kLargest = 9'007'199'254'740'992;
  const auto number = found->is_number() ? found->get<double>() : NAN;
  if (!(std::abs(number) <= kLargest)) {
    throw Problem{std::string{name} + " is not a number that makes sense."};
  }
  return static_cast<std::int64_t>(number);
}

std::uint32_t idIn(const json& given, const char* const name) {
  const auto number = numberIn(given, name, -1);
  if (number < 0 || number > UINT32_MAX) {
    throw Problem{std::string{name} + " has to be a number from read."};
  }
  return static_cast<std::uint32_t>(number);
}

bool isIn(const json& given, const char* const name, const bool otherwise) {
  const auto found = given.find(name);
  if (found == given.end()) {
    return otherwise;
  }
  if (!found->is_boolean()) {
    throw Problem{std::string{name} + " is neither true nor false."};
  }
  return found->get<bool>();
}

std::uint16_t portIn(const json& given, const char* const name) {
  constexpr int kFirst = 1024;  // The ones before that belong to the system.
  constexpr int kLast = 65'535; // The largest there is.
  const auto port = numberIn(given, name, 0);
  if (port < kFirst || port > kLast) {
    throw Problem{std::string{name} + " has to be a port from 1024 to 65535."};
  }
  return static_cast<std::uint16_t>(port);
}

input::Button buttonIn(const json& given) {
  const auto name = given.contains("button") ? textIn(given, "button") : "left";
  constexpr std::array kButtons{std::pair{"left", input::Button::left},
                                std::pair{"right", input::Button::right},
                                std::pair{"middle", input::Button::middle}};
  for (const auto& [each, button] : kButtons) {
    if (name == each) {
      return button;
    }
  }
  throw Problem{"There is no button called " + name + "."};
}

session::CommandId commandIn(const json& given) {
  auto text = textIn(given, "id");
  session::CommandId id{};
  bool isRight = !text.empty() && text.size() <= 2 * id.size();
  text.resize(2 * id.size(), '0');
  for (std::size_t at = 0; isRight && at < id.size(); ++at) {
    const auto* const from = text.data() + 2 * at;
    const auto [end, error] = std::from_chars(from, from + 2, id[at], 16);
    isRight = error == std::errc{} && end == from + 2;
  }
  if (!isRight) {
    throw Problem{"The id has to be up to 32 hexadecimal digits."};
  }
  return id;
}

std::string toHex(const session::CommandId& id) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text;
  for (const unsigned each : id) {
    text += kDigits[each >> 4];
    text += kDigits[each & 0xF];
  }
  text.resize(text.find_last_not_of('0') + 1);
  return text.empty() ? "0" : text;
}

} // namespace agent
