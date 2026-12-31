#include "windows.hpp"

#include <QGuiApplication>
#include <QScreen>

#include <algorithm>

namespace ui {
namespace {

// Of the edge of the screen, or of whatever the system has there.
constexpr int kFromEdge = 10;
constexpr int kBetweenRows = 6;    // A bit less, so that they look like they belong together.
constexpr int kAroundPicture = 32; // So that it still looks like a window over others.

} // namespace

void MainWindow::fit(const QSize picture) {
  if (picture.isEmpty() || visibility() != Windowed) {
    return;
  }
  const auto room = screen()->availableGeometry().marginsRemoved(
      {kAroundPicture, kAroundPicture, kAroundPicture, kAroundPicture});
  // Never larger than the picture itself.
  const auto most = room.size().boundedTo(picture / screen()->devicePixelRatio());
  const auto size = picture.scaled(most, Qt::KeepAspectRatio).expandedTo(minimumSize());
  setGeometry(QRect{room.center() - QPoint{size.width() / 2, size.height() / 2}, size});
}

QRect FloatingWindow::placeOf(const QQuickItem* const item) const {
  return item->mapRectToScene(item->boundingRect()).toRect().translated(corner());
}

void FloatingWindow::setFollows(QWindow* const window) {
  if (window == follows_) {
    return;
  }
  if (follows_) {
    disconnect(follows_, nullptr, this, nullptr);
  }
  follows_ = window;
  if (follows_) {
    connect(follows_, &QWindow::screenChanged, this, &FloatingWindow::followScreen);
  }
  followScreen();
  emit placeChanged();
}

QScreen* FloatingWindow::ownScreen() const {
  return follows_ && follows_->screen() != nullptr ? follows_->screen() : screen();
}

void FloatingWindow::followScreen() {
  disconnect(ofScreen_);
  ofScreen_ =
      connect(ownScreen(), &QScreen::availableGeometryChanged, this, &FloatingWindow::applyPlace);
  wasMoved_ = false; // That was on the other one.
  applyPlace();
}

QPoint FloatingWindow::origin() const {
  if (place_ == At) {
    return beside_.topLeft();
  }
  if (place_ == Beside) {
    const auto* const there = QGuiApplication::screenAt(beside_.center());
    const auto room = (there != nullptr ? there : screen())->geometry();
    const int above = beside_.top() - height() - kFromEdge;
    return {std::clamp(beside_.center().x() - width() / 2, room.left(),
                       std::max(room.left(), room.right() - width())),
            above >= room.top() ? above : beside_.bottom() + kFromEdge};
  }
  const auto room = ownScreen()->availableGeometry();
  if (place_ == Corner) {
    return {room.right() - width() - kFromEdge, room.top() + kFromEdge};
  }
  const int fromEdge = kFromEdge + row_ * (height() + kBetweenRows);
  return {room.center().x() - width() / 2,
          place_ == Top ? room.top() + fromEdge : room.bottom() - height() - fromEdge};
}

} // namespace ui
