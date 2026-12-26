#pragma once

#include <memory>

namespace desktop {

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
