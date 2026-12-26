#pragma once

#include <memory>

namespace desktop {

// Without a monitor there is nothing to capture, and a laptop with its lid closed
// locks itself again right after it was unlocked.
[[nodiscard]] bool hasMonitor();

// A screen that only exists in the computer, for as long as this does. Its size
// can be changed in the settings of the system. Only on macOS.
class VirtualScreen {
public:
  VirtualScreen();
  ~VirtualScreen();
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace desktop
