#pragma once

#include <memory>

namespace input {

// What someone writes keeps reaching the program that they write in, also when another one that
// is used behind it opens a menu, which takes the keyboard. Only on macOS. Elsewhere nothing
// that is used behind others can take it.
class KeyGuard {
public:
  KeyGuard();
  ~KeyGuard();
  // From just before something is done in that program, until a moment later.
  void watch(int program);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
