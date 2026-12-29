#include <input/mouse_hold.hpp>

#include <AppKit/AppKit.h>
#include <ApplicationServices/ApplicationServices.h>

#include <utility>

namespace input {

struct MouseHold::State {
  OnMove onMove;
  id monitor{};
};

MouseHold::MouseHold(const double x, const double y, OnMove onMove)
    : state_{std::make_unique<State>(State{.onMove = std::move(onMove)})} {
  CGWarpMouseCursorPosition({x, y});
  CGAssociateMouseAndMouseCursorPosition(false);
  constexpr NSEventMask kMoves = NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged |
                                 NSEventMaskRightMouseDragged | NSEventMaskOtherMouseDragged;
  auto* const state = state_.get();
  state->monitor =
      [NSEvent addLocalMonitorForEventsMatchingMask:kMoves
                                            handler:^NSEvent*(NSEvent* const event) {
                                              state->onMove(event.deltaX, event.deltaY);
                                              return nil;
                                            }];
}

MouseHold::~MouseHold() {
  [NSEvent removeMonitor:state_->monitor];
  CGAssociateMouseAndMouseCursorPosition(true);
}

bool MouseHold::isPossible() {
  return true;
}

} // namespace input
