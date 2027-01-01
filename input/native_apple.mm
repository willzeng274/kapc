#include "apple.hpp"
#include <input/native.hpp>

#include <desktop/permission.hpp>

#import <Foundation/Foundation.h>

#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include <IOKit/hidsystem/IOHIDShared.h>

// macOS only accepts input from other programs at the login window when they have
// this section.
__attribute__((used, section("__CGPreLoginApp,__cgpreloginapp"))) static const char kBeforeLogin[] =
    "";

#include <vector>

namespace input {
namespace {

// Gestures are not documented either. Other programs that make them use the same.
constexpr auto kGesture = static_cast<CGEventType>(29);
constexpr auto kGestureKind = static_cast<CGEventField>(110);
constexpr auto kGestureLarger = static_cast<CGEventField>(113);
constexpr auto kGesturePhase = static_cast<CGEventField>(132);
constexpr std::int64_t kZoom = 8;

CGMouseButton number(const Button button) {
  switch (button) {
  case Button::left:
    return kCGMouseButtonLeft;
  case Button::right:
    return kCGMouseButtonRight;
  default:
    return static_cast<CGMouseButton>(static_cast<int>(button) - 1);
  }
}

CGPoint pointer() {
  const auto event = CGEventCreate(nullptr);
  const auto place = CGEventGetLocation(event);
  CFRelease(event);
  return place;
}

void post(const CGEventRef event) {
  if (event != nullptr) {
    CGEventPost(kCGHIDEventTap, event);
    CFRelease(event);
  }
}

class Mac final : public Injector::Native {
public:
  explicit Mac(const io_connect_t connection) : connection_{connection} {}
  ~Mac() override { IOServiceClose(connection_); }

  [[nodiscard]] bool isAllowed() const override {
    return desktop::isAllowed(desktop::Permission::useInput);
  }

  void move(const double x, const double y, const std::set<Button>& held) override {
    // Nothing can be dragged with an ordinary move.
    postMouse(moveWith(held), {x, y}, held.empty() ? Button::left : *held.begin(), 1);
  }

  void moveBy(const int right, const int down, const std::set<Button>& held) override {
    const auto place = pointer();
    const auto event =
        CGEventCreateMouseEvent(nullptr, moveWith(held), {place.x + right, place.y + down},
                                number(held.empty() ? Button::left : *held.begin()));
    if (event != nullptr) {
      CGEventSetIntegerValueField(event, kCGMouseEventDeltaX, right);
      CGEventSetIntegerValueField(event, kCGMouseEventDeltaY, down);
      CGEventSetFlags(event, flags());
      post(event);
    }
  }

  void button(const Button button, const bool down, const int clicks) override {
    const auto type = button == Button::left ? (down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp)
                      : button == Button::right
                          ? (down ? kCGEventRightMouseDown : kCGEventRightMouseUp)
                          : (down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp);
    postMouse(type, pointer(), button, clicks);
  }

  void scroll(const int right, const int down, const bool smooth) override {
    const int part = smooth ? kScrollStep / kPixelsInStep : kScrollStep;
    // Up and left are positive here.
    post(CGEventCreateScrollWheelEvent(nullptr,
                                       smooth ? kCGScrollEventUnitPixel : kCGScrollEventUnitLine, 2,
                                       -down / part, -right / part));
  }

  void key(const int code, const Key key, const bool down, const bool repeats) override {
    if ((code & kMedia) != 0) {
      return mediaKey(code & ~kMedia, down);
    }
    NXEventData data{};
    data.key.keyCode = static_cast<UInt16>(code);
    data.key.repeat = repeats ? 1 : 0;
    if (key == kCapsLock) {
      if (down) {
        setLocks({.caps = !currentLocks()->caps});
      }
      return;
    }
    if (!isModifier(key)) {
      // This uses the modifiers that are down. Giving them once more would keep
      // shortcuts of the system from working.
      return postKey(down ? NX_KEYDOWN : NX_KEYUP, data);
    }
    if (down) {
      modifiers_.insert(key);
    } else {
      modifiers_.erase(key);
    }
    postKey(NX_FLAGSCHANGED, data);
  }

  void setLocks(const Locks& locks) override {
    IOHIDSetModifierLockState(connection_, kIOHIDCapsLockState, locks.caps);
  }

  // The way of a real keyboard is not the one that letters take.
  void tapWhileWriting(const int code, Key) override {
    for (const bool down : {true, false}) {
      const auto event = CGEventCreateKeyboardEvent(nullptr, static_cast<CGKeyCode>(code), down);
      if (event != nullptr) {
        CGEventSetFlags(event, static_cast<CGEventFlags>(0));
        post(event);
      }
    }
  }

  void write(const std::string& text) override {
    @autoreleasepool {
      constexpr NSUInteger kMostAtOnce = 20; // macOS leaves out the rest.
      NSString* const all = [NSString stringWithUTF8String:text.c_str()];
      for (NSUInteger at = 0; at < all.length;) {
        // Not in the middle of a letter that takes several numbers.
        const auto last =
            [all rangeOfComposedCharacterSequenceAtIndex:MIN(at + kMostAtOnce, all.length) - 1];
        const auto end = NSMaxRange(last);
        const auto range = NSMakeRange(at, end - at);
        std::vector<unichar> letters(range.length);
        [all getCharacters:letters.data() range:range];
        for (const bool down : {true, false}) {
          const auto event = CGEventCreateKeyboardEvent(nullptr, 0, down);
          if (event != nullptr) {
            CGEventSetFlags(event, static_cast<CGEventFlags>(0));
            CGEventKeyboardSetUnicodeString(event, letters.size(), letters.data());
            post(event);
          }
        }
        at = end;
      }
    }
  }

  void pinch(const Phase phase, const double larger) override {
    const auto event = CGEventCreate(nullptr);
    if (event == nullptr) {
      return;
    }
    CGEventSetType(event, kGesture);
    CGEventSetIntegerValueField(event, kGestureKind, kZoom);
    // 1 begins, 2 changes and 4 ends.
    CGEventSetIntegerValueField(event, kGesturePhase, 1 << (static_cast<int>(phase) - 1));
    CGEventSetDoubleValueField(event, kGestureLarger, larger);
    post(event);
  }

  void swipe(const SwipeMove& move) override {
    if (move.phase == SwipeMove::Phase::begin) {
      opens_.reset();
      if (!move.isVertical) {
        postSwipe(move, DockSwipe::kBegin);
      }
      return;
    }
    // The start has to say already whether it goes up or down.
    if (move.isVertical && !opens_) {
      if (move.way == 0) {
        return;
      }
      opens_ = move.way > 0;
      postSwipe({.phase = SwipeMove::Phase::begin, .isVertical = true}, DockSwipe::kBegin);
    }
    postSwipe(move, move.phase == SwipeMove::Phase::change ? DockSwipe::kChange
                    : move.isMeant()                       ? DockSwipe::kEnd
                                                           : DockSwipe::kCancel);
  }

private:
  void postSwipe(const SwipeMove& move, const std::int64_t phase) const {
    const auto event = CGEventCreate(nullptr);
    if (event == nullptr) {
      return;
    }
    const bool opens = move.isVertical && opens_.value_or(false);
    CGEventSetType(event, DockSwipe::kType);
    CGEventSetIntegerValueField(event, DockSwipe::kKind, DockSwipe::kOfDock);
    CGEventSetIntegerValueField(event, DockSwipe::kDirection,
                                move.isVertical ? DockSwipe::kVertical : DockSwipe::kHorizontal);
    CGEventSetIntegerValueField(event, DockSwipe::kPhase, phase);
    CGEventSetIntegerValueField(event, DockSwipe::kPhaseAgain, phase);
    CGEventSetIntegerValueField(event, DockSwipe::kOpens, opens ? 1 : 0);
    CGEventSetDoubleValueField(event, DockSwipe::kFar, opens ? -move.way : move.way);
    CGEventPost(kCGSessionEventTap, event); // The Dock does not take it from further below.
    CFRelease(event);
  }

  [[nodiscard]] IOOptionBits flags() const {
    IOOptionBits result = currentLocks()->caps ? NX_ALPHASHIFTMASK : 0;
    for (const auto& modifier : kModifierFlags) {
      result |= modifiers_.contains(modifier.key) ? modifier.bits | modifier.side : 0;
    }
    return result;
  }

  // Events made with CGEventCreateKeyboardEvent do not reach everything that
  // listens to shortcuts. These go the way of a real keyboard.
  void postKey(const UInt32 type, const NXEventData& data) const {
    const bool changes = type == NX_FLAGSCHANGED;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations" // Its successor needs an entitlement.
    IOHIDPostEvent(connection_, type, IOGPoint{0, 0}, &data, kNXEventDataVersion,
                   changes ? flags() : 0, changes ? kIOHIDSetGlobalEventFlags : 0);
#pragma clang diagnostic pop
  }

  static void mediaKey(const int code, const bool down) {
    const auto event = CGEventCreate(nullptr);
    if (event == nullptr) {
      return;
    }
    const auto state = down ? NX_KEYDOWN : NX_KEYUP;
    CGEventSetType(event, kSystemDefined);
    CGEventSetFlags(event, static_cast<CGEventFlags>(state) << 8);
    CGEventSetIntegerValueField(event, kSystemSubtype, NX_SUBTYPE_AUX_CONTROL_BUTTONS);
    CGEventSetIntegerValueField(event, kSystemData1, code << 16 | state << 8);
    CGEventSetIntegerValueField(event, kSystemData2, -1);
    post(event);
  }

  static CGEventType moveWith(const std::set<Button>& held) {
    return held.empty()                     ? kCGEventMouseMoved
           : *held.begin() == Button::left  ? kCGEventLeftMouseDragged
           : *held.begin() == Button::right ? kCGEventRightMouseDragged
                                            : kCGEventOtherMouseDragged;
  }

  void postMouse(const CGEventType type, const CGPoint place, const Button button,
                 const int clicks) const {
    const auto event = CGEventCreateMouseEvent(nullptr, type, place, number(button));
    if (event == nullptr) {
      return;
    }
    CGEventSetFlags(event, flags());
    // macOS does not count clicks itself.
    CGEventSetIntegerValueField(event, kCGMouseEventClickState, clicks);
    post(event);
  }

  io_connect_t connection_;
  std::set<Key> modifiers_;
  std::optional<bool> opens_; // Mission Control, by the swipe that goes on.
};

} // namespace

std::optional<Locks> currentLocks() {
  const auto flags = CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState);
  return Locks{.caps = (flags & kCGEventFlagMaskAlphaShift) != 0, .num = true};
}

std::unique_ptr<Injector::Native> Injector::Native::make() {
  if (!desktop::isAllowed(desktop::Permission::useInput)) {
    return nullptr;
  }
  const auto service =
      IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(kIOHIDSystemClass));
  io_connect_t connection = IO_OBJECT_NULL;
  const auto opened = IOServiceOpen(service, mach_task_self(), kIOHIDParamConnectType, &connection);
  IOObjectRelease(service);
  return opened == KERN_SUCCESS ? std::make_unique<Mac>(connection) : nullptr;
}

} // namespace input
