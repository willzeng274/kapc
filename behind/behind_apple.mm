#include <behind/behind.hpp>

#include "timing.hpp"

#include <apple.hpp>
#include <desktop/permission.hpp>
#include <video/screen.hpp>

#include <AppKit/AppKit.h>
#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <thread>

#include <dlfcn.h>

// How to do this comes from Cua Driver, https://github.com/trycua/cua
// Copyright (c) 2025 Cua AI, Inc., MIT License

namespace behind {
namespace {

using namespace std::chrono_literals;
using elements::Problem;
using input::Button;

// Fields of events that Apple does not document.
constexpr std::uint32_t kPhase = 0; // How far a click is.
constexpr std::uint32_t kProgram = 40;
constexpr std::uint32_t kWindow = 51;
constexpr std::uint32_t kGesture = 58; // The same for all events of one click.

// Reads as a message of the window server to a program.
using Record = std::array<std::uint8_t, 0xF8>;
using Process = std::array<std::uint32_t, 2>;

// What the window server can do for programs of Apple. Only there does an event for one window
// reach it wherever it is.
struct WindowServer {
  void (*post)(pid_t, CGEventRef){};
  void (*setField)(CGEventRef, std::uint32_t, std::int64_t){};
  void (*setPlace)(CGEventRef, CGPoint){};
  std::uint32_t (*connection)(){};
  std::int32_t (*ownerOf)(std::uint32_t, std::uint32_t, std::uint32_t*){};
  std::int32_t (*processOf)(std::uint32_t, Process*){};
  std::int32_t (*tell)(const Process*, const Record*){};

  static const WindowServer& get() {
    static const WindowServer server = find();
    return server;
  }

private:
  static WindowServer find() {
    WindowServer server;
    dlopen("/System/Library/PrivateFrameworks/SkyLight.framework/SkyLight", RTLD_NOW);
    bool isWhole = true;
    const auto load = [&](auto& function, const char* const name) {
      void* const found = dlsym(RTLD_DEFAULT, name);
      isWhole = isWhole && found != nullptr;
      function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(found);
    };
    load(server.post, "SLEventPostToPid");
    load(server.setField, "SLEventSetIntegerValueField");
    load(server.setPlace, "CGEventSetWindowLocation");
    load(server.connection, "SLSMainConnectionID");
    load(server.ownerOf, "SLSGetWindowOwner");
    load(server.processOf, "SLSGetConnectionPSN");
    load(server.tell, "SLPSPostEventRecordTo");
    if (!isWhole) {
      throw Problem{"this macOS has no way to use a window behind others, so bring it to the "
                    "front"};
    }
    return server;
  }
};

struct Target {
  std::uint32_t window{};
  pid_t program{};
  CGRect place{};
  bool isFront{};
};

Target find(const std::uint32_t window) {
  NSArray* const all =
      CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow, window));
  for (NSDictionary* const each in all) {
    Target target{.window = window,
                  .program = [each[(__bridge NSString*)kCGWindowOwnerPID] intValue]};
    CGRectMakeWithDictionaryRepresentation(
        (__bridge CFDictionaryRef)each[(__bridge NSString*)kCGWindowBounds], &target.place);
    target.isFront =
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == target.program;
    return target;
  }
  throw Problem{"there is no such window any more"};
}

// Whether it is made with Chromium, as Chrome and Electron are. All of these have a program of
// their own for what is in a page.
bool isChromium(const pid_t program) {
  NSString* const bundle =
      [NSRunningApplication runningApplicationWithProcessIdentifier:program].bundleURL.path;
  NSString* const frameworks = [bundle stringByAppendingPathComponent:@"Contents/Frameworks"];
  const auto namesIn = [](NSString* const folder) {
    return [NSFileManager.defaultManager contentsOfDirectoryAtPath:folder error:nil];
  };
  const auto hasRenderer = [&](NSString* const folder) {
    for (NSString* const name in namesIn(folder)) {
      if ([name hasSuffix:@"Helper (Renderer).app"]) {
        return true;
      }
    }
    return false;
  };
  bool result = hasRenderer(frameworks);
  for (NSString* const name in namesIn(frameworks)) {
    result = result || hasRenderer([NSString stringWithFormat:@"%@/%@/Helpers", frameworks, name]);
  }
  return result;
}

// The pictures of what is dragged from this program right now. AppKit puts each in a window.
std::set<std::uint32_t> draggedFrom(const pid_t program) {
  std::set<std::uint32_t> result;
  NSArray* const all =
      CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 0));
  for (NSDictionary* const each in all) {
    if ([each[(__bridge NSString*)kCGWindowOwnerPID] intValue] == program &&
        [each[(__bridge NSString*)kCGWindowLayer] intValue] == kCGDraggingWindowLevel) {
      result.insert([each[(__bridge NSString*)kCGWindowNumber] unsignedIntValue]);
    }
  }
  return result;
}

// Lets the program believe that it is in front, for as long as this lives. Nothing else learns of
// it. Without that, most only take the first click to come to the front.
class Active {
public:
  explicit Active(const Target& target) : target_{target} {
    if (!target.isFront) {
      tell(true);
      std::this_thread::sleep_for(60ms); // It takes a moment.
    }
  }
  ~Active() {
    if (!target_.isFront) {
      tell(false);
    }
  }
  Active(const Active&) = delete;
  Active& operator=(const Active&) = delete;

private:
  void tell(const bool isActive) const {
    const auto& server = WindowServer::get();
    std::uint32_t owner{};
    Process process{};
    server.ownerOf(server.connection(), target_.window, &owner);
    server.processOf(owner, &process);
    Record record{};
    record[0x04] = 0xF8;
    record[0x08] = 0x0D; // From AppKit.
    std::memcpy(&record[0x3C], &target_.window, sizeof(target_.window));
    record[0x8A] = isActive ? 1 : 2;
    server.tell(&process, &record);
  }

  const Target& target_;
};

class Mac final : public Hands {
public:
  Mac() : source_{CGEventSourceCreate(kCGEventSourceStateHIDSystemState)} {
    CGEventSourceSetLocalEventsSuppressionInterval(source_, 0); // The person goes on typing.
  }
  ~Mac() override { CFRelease(source_); }

  video::Picture picture(const elements::Window& window) override {
    if (auto picture = video::pictureOfWindow(window.id)) {
      return std::move(*picture);
    }
    throw Problem{"there is no picture of this window"};
  }

  // Moves only reach a window from the real mouse, but what is dragged with a button does too. So
  // the middle one goes down in the corner of the page and up here. As these are two places, that
  // is a click of neither. Only Chromium takes this for the mouse being there.
  void point(const elements::Window& window, const Place& at) override {
    const auto target = begin(window.id);
    if (!isChromium(target.program)) {
      throw Problem{"this app only sees the real mouse, so move without a window if the person can "
                    "spare it"};
    }
    constexpr double kFromCorner = 3; // Still in the window, where nothing is to be clicked.
    constexpr double kFrom = 6;       // Pages can want to see it move.
    constexpr int kSteps = 3;         // Each is seen as a move of its own.
    const auto& [corner, size] = target.place;
    const auto place = on(target, at);
    const How how{.clicks = 1, .phase = 3};
    mouse(target, kCGEventOtherMouseDown, Button::middle,
          {corner.x + kFromCorner, corner.y + size.height - kFromCorner}, how);
    std::this_thread::sleep_for(kFrame);
    for (int step = kSteps; step >= 0; --step) {
      const double beside = kFrom * step / kSteps;
      mouse(target, kCGEventOtherMouseDragged, Button::middle, {place.x - beside, place.y - beside},
            {.phase = 3});
      std::this_thread::sleep_for(kFrame);
    }
    mouse(target, kCGEventOtherMouseUp, Button::middle, place, how);
    std::this_thread::sleep_for(kFrame);
  }

  void click(const elements::Window& window, const Place& at, const Button button,
             const int times) override {
    const auto target = begin(window.id);
    const Active active{target};
    const auto place = on(target, at);
    prepare(target, place, button);
    for (int time = 1; time <= times; ++time) {
      for (const bool down : {true, false}) {
        mouse(target, down ? downOf(button) : upOf(button), button, place,
              {.clicks = time, .phase = 3});
        std::this_thread::sleep_for(kHold);
      }
    }
  }

  void drag(const elements::Window& window, const Place& from, const Place& to) override {
    const auto target = begin(window.id);
    // Chromium asks the real mouse whether a button is down.
    if (isChromium(target.program)) {
      throw Problem{"this drag needs the real mouse, so bring the window to the front"};
    }
    const Active active{target};
    const auto before = draggedFrom(target.program);
    const auto carries = [&] {
      return !std::ranges::includes(before, draggedFrom(target.program));
    };
    const auto moveTo = [&](const Place& place) {
      mouse(target, kCGEventLeftMouseDragged, Button::left, on(target, place),
            {.clicks = 1, .phase = 3});
    };
    prepare(target, on(target, from), Button::left);
    mouse(target, kCGEventLeftMouseDown, Button::left, on(target, from), {.clicks = 1, .phase = 3});
    std::this_thread::sleep_for(kHold);
    bool isCarried = false;
    for (int step = 1; step <= kDragSteps && !isCarried; ++step) {
      const double part = static_cast<double>(step) / kDragSteps;
      moveTo({std::lerp(from.x, to.x, part), std::lerp(from.y, to.y, part)});
      isCarried = waitFor(kFrame, carries);
    }
    // Things that can be dropped elsewhere, such as rows of a list, follow the real mouse. macOS
    // sees that no button is down there and soon drops them, where they were moved to last.
    if (isCarried) {
      const auto isDropped = [&] {
        moveTo(to);
        return !carries();
      };
      isCarried = !waitFor(kUntilDropped, isDropped);
    }
    std::this_thread::sleep_for(kHold);
    mouse(target, kCGEventLeftMouseUp, Button::left, on(target, to), {.clicks = 1, .phase = 3});
    if (isCarried) {
      throw Problem{"this was not dropped, so bring the window to the front and try again there"};
    }
  }

  void scroll(const elements::Window& window, const Place& at, const int right,
              const int down) override {
    const auto target = begin(window.id);
    const Active active{target};
    constexpr int kPart = input::kScrollStep / input::kPixelsInStep;
    // Up and left are positive here.
    const auto event = CGEventCreateScrollWheelEvent(source_, kCGScrollEventUnitPixel, 2,
                                                     -down / kPart, -right / kPart);
    CGEventSetLocation(event, on(target, at));
    post(target, event, on(target, at));
  }

  void press(const elements::Window& window, const std::vector<input::Key>& keys) override {
    const auto target = begin(window.id);
    const Active active{target};
    CGEventFlags flags = 0;
    const auto send = [&](const input::Key key, const bool down) {
      const auto code = input::toCode(key);
      if (!code || (*code & input::kMedia) != 0) {
        throw Problem{"this key is not for a window"};
      }
      for (const auto& modifier : input::kModifierFlags) {
        if (modifier.key == key) {
          const CGEventFlags bits = modifier.bits | modifier.side;
          flags = down ? flags | bits : flags & ~bits;
        }
      }
      const auto event = CGEventCreateKeyboardEvent(source_, static_cast<CGKeyCode>(*code), down);
      CGEventSetFlags(event, flags);
      postKey(target, event);
      std::this_thread::sleep_for(kFrame);
    };
    for (const auto key : keys) {
      send(key, true);
    }
    for (auto key = keys.rbegin(); key != keys.rend(); ++key) {
      send(*key, false);
    }
  }

  void write(const elements::Window& window, const std::string& text) override {
    const auto target = begin(window.id);
    const Active active{target};
    NSString* const all = [NSString stringWithUTF8String:text.c_str()];
    for (NSUInteger at = 0; at < all.length;) {
      const auto range = [all rangeOfComposedCharacterSequenceAtIndex:at];
      std::vector<unichar> letter(range.length);
      [all getCharacters:letter.data() range:range];
      for (const bool down : {true, false}) {
        const auto event = CGEventCreateKeyboardEvent(source_, 0, down);
        CGEventSetFlags(event, static_cast<CGEventFlags>(0));
        CGEventKeyboardSetUnicodeString(event, letter.size(), letter.data());
        postKey(target, event);
      }
      std::this_thread::sleep_for(kLetter);
      at = NSMaxRange(range);
    }
  }

  void open(const std::string& app, const std::string& what) override {
    NSWorkspace* const workspace = NSWorkspace.sharedWorkspace;
    NSString* const name = @(app.c_str());
    NSString* const target = @(what.c_str());
    NSURL* const thing = [target containsString:@"://"] ? [NSURL URLWithString:target]
                                                        : [NSURL fileURLWithPath:target];
    NSURL* program = nil;
    if (!app.empty()) {
      program = [workspace URLForApplicationWithBundleIdentifier:name];
      for (NSString* const folder in @[
             @"/Applications", @"/System/Applications", @"/System/Applications/Utilities",
             [NSHomeDirectory() stringByAppendingPathComponent:@"Applications"]
           ]) {
        NSString* const path = [NSString stringWithFormat:@"%@/%@.app", folder, name];
        if (program == nil && [NSFileManager.defaultManager fileExistsAtPath:path]) {
          program = [NSURL fileURLWithPath:path];
        }
      }
    } else {
      program = [workspace URLForApplicationToOpenURL:thing];
    }
    if (program == nil) {
      throw Problem{"there is no such app"};
    }
    auto* const how = [NSWorkspaceOpenConfiguration configuration];
    how.activates = NO;
    how.addsToRecentItems = NO;
    const auto done = dispatch_semaphore_create(0);
    __block NSString* why = nil;
    const auto end = ^(NSRunningApplication*, NSError* const error) {
      why = error.localizedDescription;
      dispatch_semaphore_signal(done);
    };
    if (what.empty()) {
      [workspace openApplicationAtURL:program configuration:how completionHandler:end];
    } else {
      [workspace openURLs:@[ thing ]
          withApplicationAtURL:program
                 configuration:how
             completionHandler:end];
    }
    constexpr std::int64_t kPatience = 20 * NSEC_PER_SEC; // For large ones that start.
    dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, kPatience));
    if (why != nil) {
      throw Problem{why.UTF8String};
    }
  }

private:
  // Apps drop letters that come faster than they can draw them.
  static constexpr auto kLetter = 4ms;
  // Several times for each picture, so that waiting adds nothing that anyone notices.
  static constexpr auto kLook = 4ms;
  // Longer than macOS takes to see that no button of the real mouse is down.
  static constexpr auto kUntilDropped = 1500ms;

  struct How {
    int clicks{};
    int phase{};
  };

  // Whether it happened in that time.
  static bool waitFor(const std::chrono::milliseconds time, const std::function<bool()>& happened) {
    const auto end = std::chrono::steady_clock::now() + time;
    while (!happened()) {
      if (std::chrono::steady_clock::now() >= end) {
        return false;
      }
      std::this_thread::sleep_for(kLook);
    }
    return true;
  }

  Target begin(const std::uint32_t window) {
    if (!desktop::isAllowed(desktop::Permission::useInput)) {
      throw Problem{"macOS does not allow it yet, in Privacy & Security under Accessibility"};
    }
    static_cast<void>(WindowServer::get());
    ++gesture_;
    return find(window);
  }

  static CGPoint on(const Target& target, const Place& place) {
    return {target.place.origin.x + place.x * target.place.size.width,
            target.place.origin.y + place.y * target.place.size.height};
  }
  static CGEventType downOf(const Button button) {
    return button == Button::left    ? kCGEventLeftMouseDown
           : button == Button::right ? kCGEventRightMouseDown
                                     : kCGEventOtherMouseDown;
  }
  static CGEventType upOf(const Button button) {
    return button == Button::left    ? kCGEventLeftMouseUp
           : button == Button::right ? kCGEventRightMouseUp
                                     : kCGEventOtherMouseUp;
  }

  // Programs only take a press where they already saw the mouse. And what is made with Chromium
  // does not count a click as one of a person until there was another, so it gets one far outside.
  void prepare(const Target& target, const CGPoint place, const Button button) {
    mouse(target, kCGEventMouseMoved, Button::left, place, {.phase = 2});
    std::this_thread::sleep_for(kFrame);
    if (button == Button::left) {
      // Further than any screen.
      constexpr CGPoint kOutside{-10'000, -10'000};
      mouse(target, kCGEventLeftMouseDown, Button::left, kOutside, {.clicks = 1, .phase = 1});
      mouse(target, kCGEventLeftMouseUp, Button::left, kOutside, {.clicks = 1, .phase = 2});
      std::this_thread::sleep_for(100ms); // Otherwise it would be a double click.
    }
  }

  void mouse(const Target& target, const CGEventType type, const Button button, const CGPoint place,
             const How& how) {
    const auto& server = WindowServer::get();
    const int number = button == Button::left    ? 0
                       : button == Button::right ? 1
                                                 : static_cast<int>(button) - 1;
    const auto event =
        CGEventCreateMouseEvent(source_, type, place, static_cast<CGMouseButton>(number));
    CGEventSetFlags(event, static_cast<CGEventFlags>(0)); // Not those of the person.
    server.setField(event, kPhase, how.phase);
    server.setField(event, kCGMouseEventClickState, how.clicks);
    server.setField(event, kCGMouseEventButtonNumber, number);
    server.setField(event, kCGMouseEventSubtype, 3); // As from a trackpad.
    post(target, event, place);
  }

  void post(const Target& target, const CGEventRef event, const CGPoint place) {
    const auto& server = WindowServer::get();
    server.setPlace(event, {place.x - target.place.origin.x, place.y - target.place.origin.y});
    server.setField(event, kWindow, target.window);
    server.setField(event, kCGMouseEventWindowUnderMousePointer, target.window);
    server.setField(event, kCGMouseEventWindowUnderMousePointerThatCanHandleThisEvent,
                    target.window);
    server.setField(event, kGesture, gesture_);
    postKey(target, event);
  }
  static void postKey(const Target& target, const CGEventRef event) {
    const auto& server = WindowServer::get();
    server.setField(event, kProgram, target.program);
    server.post(target.program, event);
    CFRelease(event);
  }

  CGEventSourceRef source_;
  std::int64_t gesture_{};
};

} // namespace

std::unique_ptr<Hands> Hands::make() {
  return std::make_unique<Mac>();
}

} // namespace behind
