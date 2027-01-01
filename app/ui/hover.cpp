#include "hover.hpp"

#include <QCursor>
#include <QEvent>
#include <QGuiApplication>

#include <utility>

namespace ui {
namespace {

// Longer than this looks like a mistake.
constexpr int kLookEvery = 150; // Milliseconds.

} // namespace

HoverGuard::HoverGuard(QObject* const parent) : QObject{parent} {
  timer_.setInterval(kLookEvery);
  connect(&timer_, &QTimer::timeout, this, &HoverGuard::look);
  qGuiApp->installEventFilter(this);
}
HoverGuard::~HoverGuard() {
  qGuiApp->removeEventFilter(this);
}

bool HoverGuard::eventFilter(QObject* const watched, QEvent* const event) {
  if (watched->isWindowType()) {
    auto* const window = static_cast<QWindow*>(watched);
    // Not for one that a test moves, which is somewhere else in truth.
    if ((event->type() == QEvent::Enter || event->type() == QEvent::MouseMove) &&
        window->geometry().contains(QCursor::pos())) {
      over_ = window;
      timer_.start();
    } else if (event->type() == QEvent::Leave && watched == over_) {
      over_ = nullptr;
    }
  }
  return QObject::eventFilter(watched, event);
}

void HoverGuard::look() {
  if (over_ && over_->isVisible() && over_->geometry().contains(QCursor::pos())) {
    return;
  }
  timer_.stop();
  if (const auto window = std::exchange(over_, nullptr)) {
    QEvent leave{QEvent::Leave};
    QCoreApplication::sendEvent(window, &leave);
  }
}

} // namespace ui
