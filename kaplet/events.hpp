#pragma once

#include <chrono>
#include <memory>

namespace kaplet {

// Lets the system tell this process about screens, what is copied and other things that
// change. For the main thread, and as long as anything that needs it.
class Events {
public:
  Events();
  ~Events();
  // For that long.
  void handle(std::chrono::milliseconds time);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace kaplet
