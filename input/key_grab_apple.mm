#include "apple.hpp"

#include <input/key_grab.hpp>

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <future>
#include <thread>

namespace input {
namespace {

constexpr CGEventMask kKeys = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) |
                              CGEventMaskBit(kCGEventFlagsChanged) | CGEventMaskBit(NX_SYSDEFINED);

} // namespace

struct KeyGrab::State {
  OnKey onKey;
  CFMachPortRef tap{};
  CFRunLoopRef loop{};
  std::thread thread;

  static CGEventRef onEvent(CGEventTapProxy, const CGEventType type, const CGEventRef event,
                            void* const context) {
    auto& state = *static_cast<State*>(context);
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
      CGEventTapEnable(state.tap, true);
      return event;
    }
    return state.handle(type, event) ? nullptr : event;
  }

  // False if it is not about a key.
  bool handle(const CGEventType type, const CGEventRef event) const {
    if (type == kSystemDefined) {
      const auto data = CGEventGetIntegerValueField(event, kSystemData1);
      const auto state = data >> 8 & 0xFF;
      const auto key = toKey(kMedia | static_cast<int>(data >> 16 & 0xFFFF));
      if (CGEventGetIntegerValueField(event, kSystemSubtype) != NX_SUBTYPE_AUX_CONTROL_BUTTONS ||
          !key) {
        return false;
      }
      onKey(*key, state == NX_KEYDOWN);
      return true;
    }
    const auto code = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
    const auto key = toKey(static_cast<int>(code));
    if (!key) {
      return true;
    }
    if (type != kCGEventFlagsChanged) {
      onKey(*key, type == kCGEventKeyDown);
    } else if (*key == kCapsLock) {
      // It only tells that it changed, not that it was pressed and let go.
      onKey(*key, true);
      onKey(*key, false);
    } else {
      const auto flags = CGEventGetFlags(event);
      for (const auto& modifier : kModifierFlags) {
        if (modifier.key == *key) {
          onKey(*key, (flags & modifier.side) != 0);
        }
      }
    }
    return true;
  }
};

KeyGrab::KeyGrab(OnKey onKey) : state_{std::make_unique<State>()} {
  state_->onKey = std::move(onKey);
  state_->tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                 kCGEventTapOptionDefault, kKeys, &State::onEvent, state_.get());
  if (state_->tap == nullptr) {
    return;
  }
  std::promise<void> started;
  state_->thread = std::thread{[&state = *state_, &started] {
    const auto source = CFMachPortCreateRunLoopSource(nullptr, state.tap, 0);
    state.loop = CFRunLoopGetCurrent();
    CFRunLoopAddSource(state.loop, source, kCFRunLoopCommonModes);
    // Only now, or stopping could come before there is something to stop.
    CFRunLoopPerformBlock(state.loop, kCFRunLoopCommonModes, ^{
      started.set_value();
    });
    CFRunLoopRun();
    CFRelease(source);
  }};
  started.get_future().wait();
}

KeyGrab::~KeyGrab() {
  if (state_->tap != nullptr) {
    CGEventTapEnable(state_->tap, false);
    CFRunLoopStop(state_->loop);
    state_->thread.join();
    CFRelease(state_->tap);
  }
}

bool KeyGrab::works() const {
  return state_->tap != nullptr;
}

} // namespace input
