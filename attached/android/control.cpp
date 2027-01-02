#include "control.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <locale>
#include <span>
#include <sstream>
#include <utility>

namespace android {
namespace {

enum class Kind : std::uint8_t {
  key = 0,
  text = 1,
  touch = 2,
  scroll = 3,
  clipboard = 9,
  plugIn = 12,
  report = 13,
  whole = 17,
};

// Of KeyEvent in Android.
constexpr std::uint32_t kHome = 3;
constexpr std::uint32_t kApps = 187;
// What scrcpy calls fingers that are none of the real ones.
constexpr std::int64_t kFinger = -2;
constexpr std::int64_t kOtherFinger = -3;

constexpr std::uint16_t kKeyboard = 1;
constexpr unsigned kFirstModifier = 0xE0;
constexpr unsigned kLastKey = 0xFF;
constexpr std::size_t kKeysAtOnce = 6; // As every USB keyboard can tell.
// The one of appendix B.1 in the USB device class definition for HID 1.11, without lights.
constexpr std::array<std::uint8_t, 47> kKeyboardReport{
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x75, 0x08, 0x95, 0x01, 0x81, 0x01, 0x05, 0x07, 0x19, 0x00,
    0x2A, 0xFF, 0x00, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0};

constexpr double kUnitsInStep = 64;       // How far Android scrolls for one step of a wheel.
constexpr double kMostSteps = 16;         // That one message can say.
constexpr double kApart = 0.2;            // Of the width, for two fingers that begin to pinch.
constexpr double kNearest = 0.05;         // Nearer, and Android takes them for one.
constexpr double kFarthest = 0.9;         // So that both stay on the screen.
constexpr std::size_t kLongestText = 300; // Of what scrcpy types key by key.

template <typename Number> void add(Bytes& to, const Number number) {
  const auto bits = static_cast<std::make_unsigned_t<Number>>(number);
  for (std::size_t at = sizeof(Number); at-- > 0;) {
    to.push_back(static_cast<std::byte>(bits >> 8 * at));
  }
}
void add(Bytes& to, const Kind kind) {
  add(to, static_cast<std::uint8_t>(kind));
}
void add(Bytes& to, const std::string_view text) {
  const auto bytes = std::as_bytes(std::span{text});
  to.insert(to.end(), bytes.begin(), bytes.end());
}

// With a point, whatever the language of the system.
std::optional<double> toNumber(const std::string_view text) {
  std::istringstream from{std::string{text}};
  from.imbue(std::locale::classic());
  double number{};
  const bool isNumber = from >> number && from.peek() == std::istringstream::traits_type::eof();
  return isNumber && std::isfinite(number) ? std::optional{number} : std::nullopt;
}

std::pair<std::string_view, std::string_view> cut(const std::string_view text) {
  const auto at = text.find(' ');
  return at == std::string_view::npos ? std::pair{text, std::string_view{}}
                                      : std::pair{text.substr(0, at), text.substr(at + 1)};
}

std::string unescaped(const std::string_view text) {
  std::string result;
  for (std::size_t at = 0; at < text.size(); ++at) {
    if (text[at] == '\\' && at + 1 < text.size()) {
      ++at;
      result += text[at] == 'n' ? '\n' : text[at];
    } else {
      result += text[at];
    }
  }
  return result;
}

} // namespace

Bytes Control::plugInKeyboard() {
  constexpr std::string_view kName = "kapc";
  Bytes bytes;
  add(bytes, Kind::plugIn);
  add(bytes, kKeyboard);
  add(bytes, std::uint32_t{}); // Who made it, and what it is.
  add(bytes, static_cast<std::uint8_t>(kName.size()));
  add(bytes, kName);
  add(bytes, static_cast<std::uint16_t>(kKeyboardReport.size()));
  for (const auto each : kKeyboardReport) {
    add(bytes, each);
  }
  return bytes;
}

Bytes Control::askForWhole() {
  Bytes bytes;
  add(bytes, Kind::whole);
  return bytes;
}

void Control::put(Bytes& to, const Place at) const {
  const auto pixel = [](const double part, const std::uint16_t size) {
    return std::clamp(static_cast<std::int32_t>(part * size), 0, std::max(size - 1, 0));
  };
  add(to, pixel(at.x, size_.width));
  add(to, pixel(at.y, size_.height));
  add(to, size_.width);
  add(to, size_.height);
}

void Control::touch(Bytes& to, const Touch what, const std::int64_t finger, const Place at) const {
  add(to, Kind::touch);
  add(to, static_cast<std::uint8_t>(what)); // The same numbers as in MotionEvent of Android.
  add(to, finger);
  put(to, at);
  add(to, what == Touch::up ? std::uint16_t{} : std::uint16_t{0xFFFF}); // How hard, up to 1.
  add(to, std::uint32_t{});                                             // A finger has no buttons.
  add(to, std::uint32_t{});
}

void Control::press(Bytes& to, const std::uint32_t key) const {
  for (const auto what : {Touch::down, Touch::up}) {
    add(to, Kind::key);
    add(to, static_cast<std::uint8_t>(what));
    add(to, key);
    add(to, std::uint32_t{}); // The first time,
    add(to, std::uint32_t{}); // and without Shift and the like.
  }
}

void Control::pinch(Bytes& to, const double larger) {
  const auto fingers = [&](const Touch what) {
    const double half = *apart_ / 2;
    touch(to, what, kFinger, {std::clamp(at_.x - half, 0.0, 1.0), at_.y});
    touch(to, what, kOtherFinger, {std::clamp(at_.x + half, 0.0, 1.0), at_.y});
  };
  const double next = apart_.value_or(kApart) * (1 + larger);
  if (apart_ && (next < kNearest || next > kFarthest)) {
    fingers(Touch::up); // Another pinch goes on from there.
    apart_.reset();
  }
  if (!apart_) {
    apart_ = kApart;
    fingers(Touch::down);
  }
  apart_ = std::clamp(*apart_ * (1 + larger), kNearest, kFarthest);
  fingers(Touch::move);
}

Bytes Control::letGo() {
  Bytes bytes;
  if (std::exchange(isDown_, false)) {
    touch(bytes, Touch::up, kFinger, at_);
  }
  if (apart_) {
    const double half = *std::exchange(apart_, std::nullopt) / 2;
    touch(bytes, Touch::up, kFinger, {std::clamp(at_.x - half, 0.0, 1.0), at_.y});
    touch(bytes, Touch::up, kOtherFinger, {std::clamp(at_.x + half, 0.0, 1.0), at_.y});
  }
  return bytes;
}

Bytes Control::keys() const {
  constexpr std::uint16_t kLength = 2 + kKeysAtOnce; // The modifiers, and a byte that is empty.
  std::uint8_t modifiers{};
  Bytes pressed;
  for (const auto key : held_) {
    if (key >= kFirstModifier && key < kFirstModifier + 8) {
      modifiers |= static_cast<std::uint8_t>(1U << (key - kFirstModifier));
    } else if (pressed.size() < kKeysAtOnce) {
      pressed.push_back(static_cast<std::byte>(key));
    }
  }
  pressed.resize(kKeysAtOnce);
  Bytes bytes;
  add(bytes, Kind::report);
  add(bytes, kKeyboard);
  add(bytes, kLength);
  add(bytes, modifiers);
  add(bytes, std::uint8_t{}); // Always empty.
  bytes.insert(bytes.end(), pressed.begin(), pressed.end());
  return bytes;
}

// What a keyboard has no keys for is pasted.
Bytes Control::write(const std::string& text) const {
  Bytes bytes;
  const bool canType =
      text.size() <= kLongestText && std::ranges::all_of(text, [](const char each) {
        return each == '\n' || (each >= ' ' && each <= '~');
      });
  if (canType) {
    add(bytes, Kind::text);
  } else {
    add(bytes, Kind::clipboard);
    add(bytes, std::uint64_t{}); // No answer.
    add(bytes, std::uint8_t{1}); // Paste it too.
  }
  add(bytes, static_cast<std::uint32_t>(text.size()));
  add(bytes, std::string_view{text});
  return bytes;
}

Bytes Control::read(const std::string_view line) {
  const auto [name, rest] = cut(line);
  const auto [first, second] = cut(rest);
  Bytes bytes;
  if (name == "move") {
    const auto x = toNumber(first);
    const auto y = toNumber(second);
    if (x && y) {
      if (apart_) {
        bytes = letGo();
      }
      at_ = {std::clamp(*x, 0.0, 1.0), std::clamp(*y, 0.0, 1.0)};
      if (isDown_) {
        touch(bytes, Touch::move, kFinger, at_);
      }
    }
  } else if (name == "press") {
    bytes = letGo();
    if (rest == "down") {
      isDown_ = true;
      touch(bytes, Touch::down, kFinger, at_);
    }
  } else if (name == "scroll") {
    const auto right = toNumber(first);
    const auto down = toNumber(second);
    if (right && down) {
      const auto steps = [&](const double part, const std::uint16_t size) {
        constexpr double kWhole = 0x7FFF;
        const double count = part * size / perUnit_ / kUnitsInStep;
        return static_cast<std::int16_t>(std::clamp(count / kMostSteps, -1.0, 1.0) * kWhole);
      };
      add(bytes, Kind::scroll);
      put(bytes, at_);
      add(bytes, steps(*right, size_.width));
      add(bytes, steps(-*down, size_.height)); // A wheel counts the other way.
      add(bytes, std::uint32_t{});
    }
  } else if (name == "pinch") {
    if (const auto larger = toNumber(rest); larger && !isDown_) {
      pinch(bytes, *larger);
    }
  } else if (name == "key") {
    const auto key = toNumber(first);
    if (key && *key > 0 && *key <= kLastKey) {
      const auto number = static_cast<unsigned>(*key);
      if (second == "down" ? held_.insert(number).second : held_.erase(number) > 0) {
        bytes = keys();
      }
    }
  } else if (name == "write") {
    bytes = write(unescaped(rest));
  } else if (name == "home") {
    press(bytes, kHome);
  } else if (name == "apps") {
    press(bytes, kApps);
  } else if (name == "whole") {
    bytes = askForWhole();
  }
  return bytes;
}

} // namespace android
