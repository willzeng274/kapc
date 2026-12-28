#include "windows.hpp"

#include <QGuiApplication>
#include <QScreen>

#include <algorithm>

namespace ui {
namespace {

// Of the edge of the screen, or of whatever the system has there.
constexpr int kFromEdge = 10;
constexpr int kBetweenRows = 6;
constexpr int kAroundPicture = 32;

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
  const auto room = screen()->availableGeometry();
  const int fromEdge = kFromEdge + row_ * (height() + kBetweenRows);
  return {room.center().x() - width() / 2,
          place_ == Top ? room.top() + fromEdge : room.bottom() - height() - fromEdge};
}

} // namespace ui
