#include "windows.hpp"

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

QPoint FloatingWindow::origin() const {
  const auto room = screen()->availableGeometry();
  const int fromEdge = kFromEdge + row_ * (height() + kBetweenRows);
  return {room.center().x() - width() / 2,
          place_ == Top ? room.top() + fromEdge : room.bottom() - height() - fromEdge};
}

} // namespace ui
