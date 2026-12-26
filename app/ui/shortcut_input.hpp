#pragma once

#include "../view/preferences.hpp"

#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ui {

// Waits for the next shortcut that is pressed, for one action.
class ShortcutInput : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(view::Preferences* preferences MEMBER preferences_ REQUIRED)
  Q_PROPERTY(view::Preferences::Action action MEMBER action_ REQUIRED)
  Q_PROPERTY(bool waiting READ isWaiting NOTIFY waitingChanged)

public:
  using QQuickItem::QQuickItem;
  [[nodiscard]] bool isWaiting() const { return isWaiting_; }

public slots:
  void wait();

signals:
  void waitingChanged();
  // Another action has it, or it is only a letter.
  void refused();

protected:
  void keyPressEvent(QKeyEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;

private:
  void setWaiting(bool on);

  view::Preferences* preferences_{};
  view::Preferences::Action action_{};
  bool isWaiting_{};
};

} // namespace ui
