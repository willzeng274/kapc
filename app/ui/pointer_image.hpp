#pragma once

#include "../view/device.hpp"

#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ui {

// The mouse pointer of a computer, as it looks there.
[[nodiscard]] QImage toImage(const desktop::Pointer& pointer);

class PointerImage : public QQuickPaintedItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(view::Device* device READ device WRITE setDevice NOTIFY changed REQUIRED)
  // The part of it that points.
  Q_PROPERTY(QPointF tip READ tip NOTIFY changed)

public:
  explicit PointerImage(QQuickItem* parent = nullptr);
  void paint(QPainter* painter) override;

  [[nodiscard]] view::Device* device() const { return device_; }
  void setDevice(view::Device* device);
  [[nodiscard]] QPointF tip() const { return tip_; }

signals:
  void changed();

private:
  void follow();

  QPointer<view::Device> device_;
  std::shared_ptr<const desktop::Pointer> pointer_;
  QImage image_;
  QPointF tip_;
};

} // namespace ui
