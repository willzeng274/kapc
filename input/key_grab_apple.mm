#include "key_reader_apple.hpp"

#include <input/key_grab.hpp>

#include <CoreFoundation/CoreFoundation.h>

#include <future>
#include <thread>

namespace input {
namespace {

constexpr CGEventMask kKeys = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) |
                              CGEventMaskBit(kCGEventFlagsChanged) | CGEventMaskBit(NX_SYSDEFINED);

} // namespace

struct KeyGrab::State {
  KeyReader reader;
  OnSwipe onSwipe{};
  CFMachPortRef tap{};
  CFRunLoopRef loop{};
  std::thread thread;

  static CGEventRef onEvent(CGEventTapProxy, const CGEventType type, const CGEventRef event,
                            void* const context) {
    auto& state = *static_cast<State*>(context);
    // The other reason is that this program did it. On again without anyone who answers, it would
    // hold up every key for a second.
    if (type == kCGEventTapDisabledByTimeout) {
      CGEventTapEnable(state.tap, true);
    }
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
      return event;
    }
    if (type == DockSwipe::kType) {
      return state.readSwipe(event) ? nullptr : event;
    }
    return state.reader.read(type, event) ? nullptr : event;
  }

  // False if it is something else, such as a pinch that shows the desktop.
  bool readSwipe(const CGEventRef event) {
    const auto direction = CGEventGetIntegerValueField(event, DockSwipe::kDirection);
    const bool isVertical = direction == DockSwipe::kVertical;
    if (CGEventGetIntegerValueField(event, DockSwipe::kKind) != DockSwipe::kOfDock ||
        (direction != DockSwipe::kHorizontal && !isVertical)) {
      return false;
    }
    const auto phase = CGEventGetIntegerValueField(event, DockSwipe::kPhase);
    const bool isOver = phase == DockSwipe::kCancel;
    onSwipe({.phase = phase == DockSwipe::kBegin    ? SwipeMove::Phase::begin
                      : phase == DockSwipe::kChange ? SwipeMove::Phase::change
                                                    : SwipeMove::Phase::end,
             .isVertical = isVertical,
             .way = isOver ? 0 : CGEventGetDoubleValueField(event, DockSwipe::kFar),
             .speed =
                 isOver ? 0
                        : CGEventGetDoubleValueField(event, isVertical ? DockSwipe::kSpeedUp
                                                                       : DockSwipe::kSpeedAcross)});
    return true;
  }
};

KeyGrab::KeyGrab(OnKey onKey, OnSwipe onSwipe)
    : state_{std::make_unique<State>(
          State{.reader = KeyReader{std::move(onKey)}, .onSwipe = std::move(onSwipe)})} {
  const auto wanted = kKeys | (state_->onSwipe ? CGEventMaskBit(DockSwipe::kType) : 0);
  state_->tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                 kCGEventTapOptionDefault, wanted, &State::onEvent, state_.get());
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
