#pragma once

#include "../node.hpp"

#include <SDL3/SDL.h>

#include <functional>
#include <mutex>
#include <set>

#ifdef __APPLE__
#include <input/key_grab.hpp>
#endif

namespace app {

// Sends the keyboard to another computer while it is on.
class Keyboard {
public:
  // onRelease is called, on any thread, for Control, Option (or Alt) and Escape.
  // That is the way out when everything else goes to the other computer.
  Keyboard(Node& node, const net::Key& computer, SDL_Window* window,
           std::function<void()> onRelease);
  ~Keyboard();

  void turn(bool on);
  void handle(const SDL_KeyboardEvent& event);

private:
  void send(input::Key key, bool down);

  Node& node_;
  net::Key computer_;
  [[maybe_unused]] SDL_Window* window_; // macOS does without.
  std::function<void()> onRelease_;
  bool on_{};
  std::mutex mutex_;
  std::set<input::Key> held_;
#ifdef __APPLE__
  std::unique_ptr<input::KeyGrab> grab_;
#endif
};

} // namespace app
