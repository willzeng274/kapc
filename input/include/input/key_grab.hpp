#pragma once

#include <input/keys.hpp>

#include <functional>
#include <memory>

namespace input {

// Takes every key before the system or another program does, also ⌘Tab, the Windows key and the
// like. Only on macOS and Windows. Qt can do the same on Linux.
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
