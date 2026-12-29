#pragma once

#include <memory>

namespace input {

// Control, Option, Command and Escape together, whichever program someone is in. Elsewhere
// the keys are called Control, Alt, Windows and Escape. Make it on the main thread.
class StopKey {
public:
  StopKey();
  ~StopKey();
  // False if another program has it.
  [[nodiscard]] bool works() const;
  // Since the last call.
  [[nodiscard]] bool wasPressed();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
