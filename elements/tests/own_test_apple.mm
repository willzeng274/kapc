#include <elements/elements.hpp>

#include <AppKit/AppKit.h>
#include <doctest/doctest.h>

#include <algorithm>

#include <unistd.h>

// AppKit ends a program that moves its own windows on another thread, and this always runs on one.
TEST_CASE("windows of this program are left alone") {
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSWindow* const window = [[NSWindow alloc] initWithContentRect:NSMakeRect(-5000, -5000, 50, 50)
                                                         styleMask:NSWindowStyleMaskBorderless
                                                           backing:NSBackingStoreBuffered
                                                             defer:NO];
    window.releasedWhenClosed = NO;
    [window orderBack:nil];
    const auto own = static_cast<std::uint32_t>(window.windowNumber);
    const auto reader = elements::Reader::make();
    std::vector<elements::Window> windows;
    try {
      windows = reader->windows();
    } catch (const elements::Problem&) {
      MESSAGE("this program may not read any windows");
    }
    CHECK(std::ranges::none_of(windows, [&](const auto& each) {
      return each.id == own || each.process == static_cast<std::uint32_t>(getpid());
    }));
    CHECK_THROWS_AS(reader->bringToFront(own), elements::Problem);
    CHECK_THROWS_AS(static_cast<void>(reader->read(own)), elements::Problem);
    CHECK_THROWS_AS(reader->act(own, 1, elements::Act::press, ""), elements::Problem);
    [window close];
  }
}
