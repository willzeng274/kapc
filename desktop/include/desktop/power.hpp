#pragma once

#include <memory>

namespace desktop {

// Does nothing if it is on, or if the whole computer goes to sleep.
void turnScreenOn();

// Keeps the computer awake, and also its screen if asked. Then turns that on first.
// On Linux the screen always stays on.
class StayAwake {
public:
  explicit StayAwake(bool withScreen);
  ~StayAwake();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace desktop
