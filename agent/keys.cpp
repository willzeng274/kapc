#include "keys.hpp"

#include <array>
#include <cctype>
#include <string_view>
#include <utility>

namespace agent {
namespace {

constexpr input::Key kPage = 0x70000;

struct Name {
  std::string_view name;
  int usage; // HID Usage Tables, page 0x07.
};
constexpr std::array kNames{
    Name{"enter", 0x28},     Name{"return", 0x28},   Name{"escape", 0x29}, Name{"esc", 0x29},
    Name{"backspace", 0x2A}, Name{"tab", 0x2B},      Name{"space", 0x2C},  Name{"-", 0x2D},
    Name{"minus", 0x2D},     Name{"=", 0x2E},        Name{"equals", 0x2E}, Name{"[", 0x2F},
    Name{"]", 0x30},         Name{"\\", 0x31},       Name{";", 0x33},      Name{"'", 0x34},
    Name{"`", 0x35},         Name{",", 0x36},        Name{".", 0x37},      Name{"/", 0x38},
    Name{"capslock", 0x39},  Name{"home", 0x4A},     Name{"pageup", 0x4B}, Name{"delete", 0x4C},
    Name{"end", 0x4D},       Name{"pagedown", 0x4E}, Name{"right", 0x4F},  Name{"left", 0x50},
    Name{"down", 0x51},      Name{"up", 0x52},       Name{"ctrl", 0xE0},   Name{"control", 0xE0},
    Name{"shift", 0xE1},     Name{"alt", 0xE2},      Name{"option", 0xE2}, Name{"opt", 0xE2},
    Name{"cmd", 0xE3},       Name{"command", 0xE3},  Name{"win", 0xE3},    Name{"super", 0xE3},
    Name{"meta", 0xE3}};

std::optional<input::Key> toKey(const std::string_view name) {
  const auto key = [](const int usage) { return kPage + static_cast<input::Key>(usage); };
  if (name.size() == 1) {
    const char letter = name.front();
    if (letter >= 'a' && letter <= 'z') {
      return key(0x04 + letter - 'a');
    }
    if (letter >= '1' && letter <= '9') {
      return key(0x1E + letter - '1');
    }
    if (letter == '0') {
      return key(0x27);
    }
  }
  if (name.size() >= 2 && name.size() <= 3 && name.front() == 'f') {
    int number = 0;
    for (const char digit : name.substr(1)) {
      if (digit < '0' || digit > '9') {
        return std::nullopt;
      }
      number = number * 10 + digit - '0';
    }
    constexpr int kLast = 12; // The codes after that are for other keys.
    return number >= 1 && number <= kLast ? std::optional{key(0x3A + number - 1)} : std::nullopt;
  }
  for (const auto& each : kNames) {
    if (each.name == name) {
      return key(each.usage);
    }
  }
  return std::nullopt;
}

} // namespace

std::optional<std::vector<input::Key>> toKeys(const std::string& text) {
  std::vector<input::Key> keys;
  std::string name;
  const auto finish = [&] {
    const auto key = toKey(std::exchange(name, {}));
    if (key) {
      keys.push_back(*key);
    }
    return key.has_value();
  };
  for (const char each : text) {
    if (each == '+') {
      if (!finish()) {
        return std::nullopt;
      }
    } else if (each != ' ') {
      name += static_cast<char>(std::tolower(static_cast<unsigned char>(each)));
    }
  }
  return finish() ? std::optional{keys} : std::nullopt;
}

} // namespace agent
