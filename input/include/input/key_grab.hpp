#pragma once

#include <input/keys.hpp>

#include <functional>
#include <memory>

namespace input {

// Takes every key before macOS or another program does, also ⌘Tab and the like.
// Only on macOS. SDL can do the same on other systems.
class KeyGrab {
public:
  // Called on another thread. A key that stays down is pressed again and again.
  using OnKey = std::function<void(Key key, bool down)>;

  explicit KeyGrab(OnKey onKey);
  ~KeyGrab();
  // False if this program may not do it.
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
