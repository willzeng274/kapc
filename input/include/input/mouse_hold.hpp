#pragma once

#include <functional>
#include <memory>

namespace input {

// Keeps the pointer of this computer where it is, and tells how far the mouse moves instead. For
// games on another computer, where the edge of the screen must not stop it. Everything is as before
// once it is gone, also after a crash.
class MouseHold {
public:
  // In the units of the desktop, to the right and down.
  using OnMove = std::function<void(double right, double down)>;

  // On the main thread. The place is on the desktop, and inside the window that gets the clicks.
  MouseHold(double x, double y, OnMove onMove);
  ~MouseHold();
  MouseHold(const MouseHold&) = delete;
  MouseHold& operator=(const MouseHold&) = delete;

  // Wayland does not let a program do it this way.
  [[nodiscard]] static bool isPossible();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
