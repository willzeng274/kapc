#include "windows.hpp"

#include <QGuiApplication>

#include <chrono>
#include <utility>

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

// Qt counts from the top, also when it tells screen readers where something is.
@interface KapcTopDownView : NSView
@end
@implementation KapcTopDownView
- (BOOL)isFlipped {
  return YES;
}
@end

namespace ui {
namespace {

using namespace std::chrono_literals;

// macOS does not say it, and it is only for a hint.
constexpr auto kLookEvery = 500ms;

NSRect toNative(const QRect& place) {
  // AppKit counts from the bottom of the first screen.
  const auto height = NSScreen.screens.firstObject.frame.size.height;
  return NSMakeRect(place.x(), height - place.y() - place.height(), place.width(), place.height());
}

} // namespace

MainWindow::MainWindow(QWindow* const parent) : QQuickWindow{parent} {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
  setFlags(Qt::Window | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
#endif
  // The page has its own title there. Others, as the window menu, still need the name.
  connect(this, &QWindow::visibleChanged, this, [this](const bool isShown) {
    if (isShown && QGuiApplication::platformName() == QLatin1String{"cocoa"}) {
      auto* const view = (__bridge NSView*)reinterpret_cast<void*>(winId());
      view.window.titleVisibility = NSWindowTitleHidden;
      showButtons();
    }
  });
  timer_.setInterval(kLookEvery);
  connect(&timer_, &QTimer::timeout, this, [this] {
    if (const bool isKept = IsSecureEventInputEnabled(); isKept != isKeyboardKept_) {
      isKeyboardKept_ = isKept;
      emit keyboardKeptChanged();
    }
  });
  connect(this, &QWindow::activeChanged, this,
          [this] { isActive() ? timer_.start() : timer_.stop(); });
}

void MainWindow::setHasButtons(const bool on) {
  if (std::exchange(hasButtons_, on) != on) {
    showButtons();
    emit hasButtonsChanged();
  }
}

void MainWindow::showButtons() {
  if (handle() == nullptr || QGuiApplication::platformName() != QLatin1String{"cocoa"}) {
    return;
  }
  auto* const view = (__bridge NSView*)reinterpret_cast<void*>(winId());
  for (const auto button : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    [view.window standardWindowButton:button].hidden = !hasButtons_;
  }
}

int MainWindow::titleInset() {
  return 78;
}

// Qt cannot make a panel that never activates its program, and changing that later has
// no effect. So this is a panel of our own, with the Qt window inside.
struct FloatingWindow::Native {
  NSPanel* panel{};
  QWindow* inside{};
};

FloatingWindow::FloatingWindow(QWindow* const parent)
    : QQuickWindow{parent}, native_{std::make_unique<Native>()} {
  setColor(Qt::transparent);
  // Or showing it takes the keyboard from the screen of the other computer.
  setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
  // Afterwards, because a new place in the middle of a new size makes Qt lose one of them.
  connect(this, &QWindow::widthChanged, this, &FloatingWindow::applyPlace, Qt::QueuedConnection);
  connect(this, &QWindow::heightChanged, this, &FloatingWindow::applyPlace, Qt::QueuedConnection);
  connect(this, &FloatingWindow::placeChanged, this, &FloatingWindow::applyPlace);
}

FloatingWindow::~FloatingWindow() {
  setParent(nullptr);
  delete native_->inside;
  [native_->panel close];
}

void FloatingWindow::setFloating(const bool on) {
  if (on == isFloating_) {
    return;
  }
  isFloating_ = on;
  if (native_->panel == nil && QGuiApplication::platformName() == QLatin1String{"cocoa"}) {
    auto* const panel = [[NSPanel alloc]
        initWithContentRect:NSMakeRect(0, 0, 1, 1)
                  styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                    backing:NSBackingStoreBuffered
                      defer:YES];
    panel.level = NSStatusWindowLevel;
    panel.collectionBehavior =
        NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
        NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
    panel.hidesOnDeactivate = NO;
    panel.becomesKeyOnlyIfNeeded = YES;
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.releasedWhenClosed = NO;
    panel.acceptsMouseMovedEvents = YES;
    panel.contentView = [[KapcTopDownView alloc] init];
    native_->panel = panel;
    native_->inside = QWindow::fromWinId(reinterpret_cast<WId>((__bridge void*)panel.contentView));
    setParent(native_->inside);
    auto* const view = (__bridge NSView*)reinterpret_cast<void*>(winId());
    // Qt only tracks the mouse while its program is active.
    [view addTrackingArea:[[NSTrackingArea alloc]
                              initWithRect:NSZeroRect
                                   options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
                                           NSTrackingActiveAlways | NSTrackingInVisibleRect
                                     owner:view
                                  userInfo:nil]];
  }
  followScreen();
  setVisible(on);
  if (!on) {
    [native_->panel orderOut:nil];
  } else if (place_ == At) {
    applyPlace(); // Only what is visible can be above another.
  } else {
    [native_->panel orderFrontRegardless];
  }
  emit floatingChanged();
}

void FloatingWindow::applyPlace() {
  if (native_->panel == nil) { // Without the windows of macOS, as in tests.
    return setPosition(origin());
  }
  native_->panel.ignoresMouseEvents = place_ == Beside || place_ == At;
  setPosition(0, 0);
  auto frame = toNative({origin(), size()});
  if (wasMoved_) { // Around the same middle.
    const auto now = native_->panel.frame;
    frame.origin = NSMakePoint(NSMidX(now) - frame.size.width / 2, NSMinY(now));
  }
  [native_->panel setFrame:frame display:YES];
  if (place_ == At && isFloating_) {
    native_->panel.level = NSNormalWindowLevel;
    // Above one that is gone would be above all others.
    const bool isThere =
        [CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow,
                                                      static_cast<CGWindowID>(above_))) count] != 0;
    isThere ? [native_->panel orderWindow:NSWindowAbove relativeTo:above_]
            : [native_->panel orderOut:nil];
  }
}

QPoint FloatingWindow::corner() const {
  if (native_->panel == nil) {
    return position();
  }
  const auto frame = native_->panel.frame;
  const auto height = NSScreen.screens.firstObject.frame.size.height;
  return {static_cast<int>(NSMinX(frame)), static_cast<int>(height - NSMaxY(frame))};
}

void FloatingWindow::startMove() {
  wasMoved_ = true;
  if (NSApp.currentEvent != nil) {
    [native_->panel performWindowDragWithEvent:NSApp.currentEvent];
  }
}

} // namespace ui
