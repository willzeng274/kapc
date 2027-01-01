#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWindow>

namespace ui {

// Tells a window that the mouse left it. Systems do not always do that: another computer or program
// can move the mouse, and a program that is not in front any more hears nothing. Then buttons would
// stay lit, and their hints would stay open.
class HoverGuard final : public QObject {
  Q_OBJECT
public:
  explicit HoverGuard(QObject* parent = nullptr);
  ~HoverGuard() override;

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void look();

  QTimer timer_;
  QPointer<QWindow> over_;
};

} // namespace ui
