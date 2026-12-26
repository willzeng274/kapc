#include "shortcut_input.hpp"

#include "keys.hpp"

namespace ui {

void ShortcutInput::wait() {
  forceActiveFocus();
  setWaiting(true);
}

void ShortcutInput::setWaiting(const bool on) {
  if (on != isWaiting_) {
    isWaiting_ = on;
    emit waitingChanged();
  }
}

void ShortcutInput::keyPressEvent(QKeyEvent* const event) {
  const auto key = toKey(*event);
  if (!isWaiting_ || event->isAutoRepeat() || !key || input::isModifier(*key)) {
    return event->ignore();
  }
  const auto modifiers = toModifiers(event->modifiers());
  const bool isCancelled = event->key() == Qt::Key_Escape && modifiers == 0;
  if (!isCancelled && !preferences_->setShortcut(static_cast<app::Action>(action_),
                                                 {.key = *key, .modifiers = modifiers})) {
    emit refused();
    return;
  }
  setWaiting(false);
}

void ShortcutInput::focusOutEvent(QFocusEvent* const event) {
  QQuickItem::focusOutEvent(event);
  setWaiting(false);
}

} // namespace ui
