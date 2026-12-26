#include "key_reader_apple.hpp"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace {

using input::Key;

constexpr Key kC = 0x70006;
constexpr Key kLeftShift = 0x700E1;
constexpr Key kLeftCommand = 0x700E3;
constexpr Key kRightCommand = 0x700E7;

struct Reads {
  std::vector<std::pair<Key, bool>> keys;
  input::KeyReader reader{[this](const Key key, const bool down) { keys.emplace_back(key, down); }};

  void event(const CGEventType type, const Key key, const CGEventFlags flags) {
    const auto made = CGEventCreateKeyboardEvent(
        nullptr, static_cast<CGKeyCode>(*input::toCode(key)), type != kCGEventKeyUp);
    CGEventSetType(made, type);
    CGEventSetFlags(made, flags);
    CHECK(reader.read(type, made));
    CFRelease(made);
  }
};
using Keys = std::vector<std::pair<Key, bool>>;

} // namespace

TEST_CASE("a modifier that only comes with another key goes down and up around it") {
  Reads reads;
  SUBCASE("typed by a program, which does not tell the side") {
    reads.event(kCGEventKeyDown, kC, kCGEventFlagMaskShift);
    reads.event(kCGEventKeyUp, kC, kCGEventFlagMaskShift);
    CHECK(reads.keys == Keys{{kLeftShift, true}, {kC, true}, {kC, false}, {kLeftShift, false}});
  }
  SUBCASE("held since before the keys were read") {
    const CGEventFlags flags = kCGEventFlagMaskCommand | NX_DEVICERCMDKEYMASK;
    reads.event(kCGEventKeyDown, kC, flags);
    reads.event(kCGEventKeyUp, kC, flags);
    reads.event(kCGEventFlagsChanged, kRightCommand, 0);
    CHECK(reads.keys == Keys{{kRightCommand, true},
                             {kC, true},
                             {kC, false},
                             {kRightCommand, false},
                             {kRightCommand, false}});
  }
}

TEST_CASE("a modifier that went down stays down until it is let go") {
  Reads reads;
  const CGEventFlags left = kCGEventFlagMaskCommand | NX_DEVICELCMDKEYMASK;
  reads.event(kCGEventFlagsChanged, kLeftCommand, left);
  reads.event(kCGEventKeyDown, kC, left);
  reads.event(kCGEventKeyUp, kC, left);
  reads.event(kCGEventFlagsChanged, kRightCommand, left | NX_DEVICERCMDKEYMASK);
  reads.event(kCGEventFlagsChanged, kLeftCommand, kCGEventFlagMaskCommand | NX_DEVICERCMDKEYMASK);
  reads.event(kCGEventFlagsChanged, kRightCommand, 0);
  CHECK(reads.keys == Keys{{kLeftCommand, true},
                           {kC, true},
                           {kC, false},
                           {kRightCommand, true},
                           {kLeftCommand, false},
                           {kRightCommand, false}});
}
