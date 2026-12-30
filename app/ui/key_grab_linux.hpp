#pragma once

#include <QWindow>

#include <memory>

namespace ui {

// Takes every key before the desktop does, also Super and Alt+Tab, while that window has the
// keyboard. X11 lets any program do that. With Wayland the desktop decides, and may ask first.
class KeyGrab {
public:
  explicit KeyGrab(QWindow& window);
  ~KeyGrab();
  // False if this desktop has no way to do it.
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace ui
