#pragma once

#include <input/keys.hpp>
#include <input/swipe.hpp>

#include <functional>
#include <memory>

namespace input {

// Takes every key before the system or another program does, also ⌘Tab, the Windows key and the
// like. Only on macOS and Windows. Qt can do the same on Linux.
class KeyGrab {
public:
  // Called on another thread. A key that stays down is pressed again and again.
  using OnKey = std::function<void(Key key, bool down)>;

  // The same for swipes that the system would use itself, on macOS. Without it they stay here.
  using OnSwipe = std::function<void(const SwipeMove& move)>;

  explicit KeyGrab(OnKey onKey, OnSwipe onSwipe = {});
  ~KeyGrab();
  // False if this program may not do it.
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace input
