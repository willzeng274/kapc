#include "key_reader_apple.hpp"

#include <algorithm>
#include <utility>

namespace input {
namespace {

// Typing programs often do not tell which side it is on.
bool isDown(const ModifierFlags& modifier, const CGEventFlags flags) {
  std::uint32_t sides = 0;
  for (const auto& each : kModifierFlags) {
    sides |= each.bits == modifier.bits ? each.side : 0;
  }
  const bool isLeft =
      std::ranges::find(kModifierFlags, modifier.bits, &ModifierFlags::bits)->key == modifier.key;
  return (flags & sides) != 0 ? (flags & modifier.side) != 0
                              : isLeft && (flags & modifier.bits) != 0;
}

} // namespace

bool KeyReader::read(const CGEventType type, const CGEventRef event) {
  if (type == kSystemDefined) {
    const auto data = CGEventGetIntegerValueField(event, kSystemData1);
    const auto state = data >> 8 & 0xFF;
    const auto key = toKey(kMedia | static_cast<int>(data >> 16 & 0xFFFF));
    if (CGEventGetIntegerValueField(event, kSystemSubtype) != NX_SUBTYPE_AUX_CONTROL_BUTTONS ||
        !key) {
      return false;
    }
    onKey_(*key, state == NX_KEYDOWN);
    return true;
  }
  const auto key =
      toKey(static_cast<int>(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode)));
  if (!key) {
    return true;
  }
  const auto flags = CGEventGetFlags(event);
  if (type == kCGEventKeyDown) {
    addModifiers(flags);
    onKey_(*key, true);
  } else if (type == kCGEventKeyUp) {
    onKey_(*key, false);
    for (const auto modifier : std::exchange(added_, {})) {
      onKey_(modifier, false);
    }
  } else if (*key == kCapsLock) {
    // It only tells that it changed, not that it was pressed and let go.
    onKey_(*key, true);
    onKey_(*key, false);
  } else if (const auto* const modifier =
                 std::ranges::find(kModifierFlags, *key, &ModifierFlags::key);
             modifier != std::end(kModifierFlags)) {
    const bool down = isDown(*modifier, flags);
    down ? static_cast<void>(held_.insert(*key)) : static_cast<void>(held_.erase(*key));
    added_.erase(*key);
    onKey_(*key, down);
  }
  return true;
}

void KeyReader::addModifiers(const CGEventFlags flags) {
  for (const auto& modifier : kModifierFlags) {
    const bool isKnown = std::ranges::any_of(kModifierFlags, [&](const auto& each) {
      return each.bits == modifier.bits && (held_.contains(each.key) || added_.contains(each.key));
    });
    if (!isKnown && isDown(modifier, flags)) {
      added_.insert(modifier.key);
      onKey_(modifier.key, true);
    }
  }
}

} // namespace input
