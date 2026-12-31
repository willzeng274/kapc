#include <input/key_guard.hpp>

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include <unistd.h>

namespace input {
namespace {

using Clock = std::chrono::steady_clock;

// How the window server tells a program about its keyboard. Apple does not document it.
constexpr auto kNews = static_cast<CGEventType>(21);
constexpr auto kWhat = static_cast<CGEventField>(64);
constexpr auto kWho = static_cast<CGEventField>(73);
constexpr std::int64_t kTaken = 0x4000;
constexpr std::int64_t kReturned = 0x8000;

constexpr CGEventMask kWanted = CGEventMaskBit(kNews) | CGEventMaskBit(kCGEventKeyDown) |
                                CGEventMaskBit(kCGEventKeyUp) |
                                CGEventMaskBit(kCGEventFlagsChanged);
// An app can take a moment until it opens a menu.
constexpr std::chrono::seconds kAfter{2};
constexpr CFTimeInterval kLookEvery = 0.5; // In seconds. Some times within kAfter.

} // namespace

struct KeyGuard::State {
  CFMachPortRef tap{};
  CFRunLoopRef loop{};
  std::thread thread;
  std::atomic<int> program{};
  std::atomic<Clock::time_point> until{};
  pid_t writesIn{}; // While the other one has the keyboard. Only used on the thread.

  // False if nobody else gets it.
  bool pass(const CGEventType type, const CGEventRef event) {
    const auto get = [&](const CGEventField field) {
      return CGEventGetIntegerValueField(event, field);
    };
    const auto to = static_cast<pid_t>(get(kCGEventTargetUnixProcessID));
    if (type == kNews) {
      if (get(kWhat) == kTaken && get(kWho) == program && to != program) {
        writesIn = to;
        return false;
      }
      if (get(kWhat) == kReturned && to == writesIn) {
        writesIn = 0;
        return false;
      }
      return true;
    }
    if (writesIn == 0 || to != program || get(kCGEventSourceUnixProcessID) == getpid()) {
      return true;
    }
    if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != writesIn) {
      writesIn = 0; // They went there themselves.
      return true;
    }
    const auto copy = CGEventCreateCopy(event); // The one here cannot be sent anywhere else.
    CGEventPostToPid(writesIn, copy);
    CFRelease(copy);
    return false;
  }

  static CGEventRef onEvent(CGEventTapProxy, const CGEventType type, const CGEventRef event,
                            void* const context) {
    auto& state = *static_cast<State*>(context);
    if (type == kCGEventTapDisabledByTimeout) {
      CGEventTapEnable(state.tap, true);
    }
    // The other reason is that this program did it.
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
      return event;
    }
    return state.pass(type, event) ? event : nullptr;
  }

  static void onTimer(CFRunLoopTimerRef, void* const context) {
    auto& state = *static_cast<State*>(context);
    if (state.writesIn == 0 && Clock::now() > state.until.load()) {
      CGEventTapEnable(state.tap, false); // Nothing of the person passes here without need.
    }
  }
};

KeyGuard::KeyGuard() : state_{std::make_unique<State>()} {
  state_->tap = CGEventTapCreate(kCGAnnotatedSessionEventTap, kCGHeadInsertEventTap,
                                 kCGEventTapOptionDefault, kWanted, &State::onEvent, state_.get());
  if (state_->tap == nullptr) {
    return; // It may not. Then it may not use anything either.
  }
  CGEventTapEnable(state_->tap, false);
  std::promise<void> started;
  state_->thread = std::thread{[&state = *state_, &started] {
    const auto source = CFMachPortCreateRunLoopSource(nullptr, state.tap, 0);
    CFRunLoopTimerContext context{.info = &state};
    const auto timer = CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent(), kLookEvery, 0, 0,
                                            &State::onTimer, &context);
    state.loop = CFRunLoopGetCurrent();
    CFRunLoopAddSource(state.loop, source, kCFRunLoopCommonModes);
    CFRunLoopAddTimer(state.loop, timer, kCFRunLoopCommonModes);
    // Only now, or stopping could come before there is something to stop.
    CFRunLoopPerformBlock(state.loop, kCFRunLoopCommonModes, ^{
      started.set_value();
    });
    CFRunLoopRun();
    CFRelease(timer);
    CFRelease(source);
  }};
  started.get_future().wait();
}

KeyGuard::~KeyGuard() {
  if (state_->tap != nullptr) {
    CGEventTapEnable(state_->tap, false);
    CFRunLoopStop(state_->loop);
    state_->thread.join();
    CFRelease(state_->tap);
  }
}

void KeyGuard::watch(const int program) {
  if (state_->tap != nullptr) {
    state_->until = Clock::now() + kAfter;
    state_->program = program;
    CGEventTapEnable(state_->tap, true);
  }
}

} // namespace input
