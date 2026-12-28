#include "windows.hpp"

namespace ui {

MainWindow::MainWindow(QWindow* const parent) : QQuickWindow{parent} {}

int MainWindow::titleInset() {
  return 14; // The title of the system is above ours.
}

struct FloatingWindow::Native {};

FloatingWindow::FloatingWindow(QWindow* const parent) : QQuickWindow{parent} {
  setColor(Qt::transparent);
  setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
           Qt::WindowDoesNotAcceptFocus);
  connect(this, &QWindow::widthChanged, this, &FloatingWindow::applyPlace);
  connect(this, &QWindow::heightChanged, this, &FloatingWindow::applyPlace);
  connect(this, &FloatingWindow::placeChanged, this, &FloatingWindow::applyPlace);
}
FloatingWindow::~FloatingWindow() = default;

void FloatingWindow::setFloating(const bool on) {
  if (on == isFloating_) {
    return;
  }
  isFloating_ = on;
  wasMoved_ = false;
  applyPlace();
  setVisible(on);
  emit floatingChanged();
}

QPoint FloatingWindow::corner() const {
  return position();
}

void FloatingWindow::applyPlace() {
  setFlag(Qt::WindowTransparentForInput, place_ == Beside || place_ == At);
  if (!wasMoved_) {
    setPosition(origin());
  }
}

void FloatingWindow::startMove() {
  wasMoved_ = true;
  startSystemMove();
}

} // namespace ui
