#include "windows.hpp"

#include <QGuiApplication>
#include <QScreen>

#include <algorithm>
#include <utility>

namespace ui {

MainWindow::MainWindow(QWindow* const parent) : QQuickWindow{parent} {}

void MainWindow::setHasButtons(const bool on) {
  if (std::exchange(hasButtons_, on) != on) {
    emit hasButtonsChanged();
  }
}

// Only on macOS do they lie on the page.
void MainWindow::showButtons() {}

int MainWindow::titleInset() {
  return 14; // The title of the system is above ours.
}

struct FloatingWindow::Native {};

FloatingWindow::FloatingWindow(QWindow* const parent) : QQuickWindow{parent} {
  setColor(Qt::transparent);
  setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus);
  // Afterwards, because a new place in the middle of a new size makes Qt lose one of them.
  connect(this, &QWindow::widthChanged, this, &FloatingWindow::applyPlace, Qt::QueuedConnection);
  connect(this, &QWindow::heightChanged, this, &FloatingWindow::applyPlace, Qt::QueuedConnection);
  connect(this, &FloatingWindow::placeChanged, this, &FloatingWindow::applyPlace);
}
FloatingWindow::~FloatingWindow() = default;

void FloatingWindow::setFloating(const bool on) {
  if (on == isFloating_) {
    return;
  }
  isFloating_ = on;
  followScreen();
  setVisible(on);
  emit floatingChanged();
}

QPoint FloatingWindow::corner() const {
  return position();
}

void FloatingWindow::applyPlace() {
  setFlag(Qt::WindowTransparentForInput, place_ == Beside || place_ == At);
  auto next = origin();
  if (wasMoved_) { // Around the same middle, as far as there is room.
    const auto* const there = QGuiApplication::screenAt(geometry().center());
    const auto room = (there != nullptr ? there : ownScreen())->availableGeometry();
    const auto within = [](const int at, const int size, const int start, const int whole) {
      return std::clamp(at, start, std::max(start, start + whole - size));
    };
    next = {within(x() + (shownWidth_ - width()) / 2, width(), room.x(), room.width()),
            within(place_ == Bottom ? y() + shownHeight_ - height() : y(), height(), room.y(),
                   room.height())};
  }
  shownWidth_ = width();
  shownHeight_ = height();
  setPosition(next);
}

void FloatingWindow::startMove() {
  wasMoved_ = true;
  startSystemMove();
}

} // namespace ui
