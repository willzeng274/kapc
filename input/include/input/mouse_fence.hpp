#pragma once

#include <functional>
#include <memory>

namespace input {

// Keeps the pointer of this computer inside a part of the desktop, while the mouse works on another
// computer. Everything is as before once it is gone, also after a crash.
class MouseFence {
public:
  // On the desktop, as the system counts.
  struct Area {
    double left{};
    double top{};
    double width{};
    double height{};
    bool operator==(const Area&) const = default;
  };
  // Where it was stopped, for systems that do not tell the window. From any thread.
  using OnStopped = std::function<void(double x, double y)>;

  // On the main thread.
  MouseFence(const Area& area, OnStopped onStopped);
  ~MouseFence();
  MouseFence(const MouseFence&) = delete;
  MouseFence& operator=(const MouseFence&) = delete;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
