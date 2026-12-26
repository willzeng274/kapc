#pragma once

#include <memory>

namespace desktop {

// Turns the screen on if it sleeps, and keeps it on.
class StayAwake {
public:
  StayAwake();
  ~StayAwake();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace desktop
