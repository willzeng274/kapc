#include "events.hpp"

#import <AppKit/AppKit.h>

namespace kaplet {

struct Events::State {};

Events::Events() {
  // Without this, macOS keeps telling a process about the screens it had at the start.
  NSApplicationLoad();
}
Events::~Events() = default;

void Events::handle(const std::chrono::milliseconds time) {
  @autoreleasepool {
    NSDate* const end =
        [NSDate dateWithTimeIntervalSinceNow:std::chrono::duration<double>{time}.count()];
    while (NSEvent* const event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                     untilDate:end
                                                        inMode:NSDefaultRunLoopMode
                                                       dequeue:YES]) {
      [NSApp sendEvent:event];
    }
  }
}

} // namespace kaplet
