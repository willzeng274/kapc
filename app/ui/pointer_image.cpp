#include "pointer_image.hpp"

#include <QPainter>

namespace ui {

QImage toImage(const desktop::Pointer& pointer) {
  const QImage image{reinterpret_cast<const uchar*>(pointer.pixels.data()), pointer.width,
                     pointer.height, QImage::Format_ARGB32};
  auto copy = image.copy(); // The pointer can go before it.
  copy.setDevicePixelRatio(pointer.scale);
  return copy;
}

PointerImage::PointerImage(QQuickItem* const parent) : QQuickPaintedItem{parent} {}

void PointerImage::setDevice(view::Device* const device) {
  if (device == device_) {
    return;
  }
  if (device_) {
    disconnect(device_, nullptr, this, nullptr);
  }
  device_ = device;
  if (device_) {
    connect(device_, &view::Device::changed, this, &PointerImage::follow);
  }
  follow();
  emit changed();
}

void PointerImage::follow() {
  const auto now = device_ ? device_->computer().pointer : nullptr;
  if (now == pointer_) {
    return;
  }
  pointer_ = now;
  image_ = pointer_ ? toImage(*pointer_) : QImage{};
  tip_ = pointer_ ? QPointF(pointer_->left, pointer_->top) / pointer_->scale : QPointF{};
  setSize(image_.deviceIndependentSize());
  update();
  emit changed();
}

void PointerImage::paint(QPainter* const painter) {
  painter->drawImage(QPointF{}, image_);
}

} // namespace ui
