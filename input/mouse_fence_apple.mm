#include <input/mouse_fence.hpp>

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>

#include <algorithm>
#include <utility>

namespace input {

// macOS has no function for this, so the pointer is put back whenever it got out.
struct MouseFence::State {
  Area area;
  OnStopped onStopped;
  id inside{};
  id outside{};

  void look() const {
    const auto event = CGEventCreate(nullptr);
    if (event == nullptr) {
      return;
    }
    const auto now = CGEventGetLocation(event);
    CFRelease(event);
    const CGPoint wanted{std::clamp(now.x, area.left, area.left + area.width - 1),
                         std::clamp(now.y, area.top, area.top + area.height - 1)};
    if (!CGPointEqualToPoint(now, wanted)) {
      CGWarpMouseCursorPosition(wanted);
      CGAssociateMouseAndMouseCursorPosition(true); // Otherwise the mouse stops for 0.25 seconds.
      onStopped(wanted.x, wanted.y);
    }
  }
};

MouseFence::MouseFence(const Area& area, OnStopped onStopped)
    : state_{std::make_unique<State>(State{.area = area, .onStopped = std::move(onStopped)})} {
  constexpr NSEventMask kMoves = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged |
                                 NSEventMaskRightMouseDragged | NSEventMaskOtherMouseDragged;
  auto* const state = state_.get();
  state->look();
  state->inside = [NSEvent addLocalMonitorForEventsMatchingMask:kMoves
                                                        handler:^NSEvent*(NSEvent* const event) {
                                                          state->look();
                                                          return event;
                                                        }];
  state->outside = [NSEvent addGlobalMonitorForEventsMatchingMask:kMoves
                                                          handler:^(NSEvent*) {
                                                            state->look();
                                                          }];
}

MouseFence::~MouseFence() {
  [NSEvent removeMonitor:state_->inside];
  [NSEvent removeMonitor:state_->outside];
}

} // namespace input
