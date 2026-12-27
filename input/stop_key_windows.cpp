#include <input/stop_key.hpp>

#include <windows.h>

#include <atomic>
#include <future>
#include <thread>

namespace input {

// Windows sends these to the thread that asked, so it has one of its own.
struct StopKey::State {
  std::atomic<bool> wasPressed{};
  bool works{};
  DWORD id{};
  std::thread thread;
};

StopKey::StopKey() : state_{std::make_unique<State>()} {
  std::promise<bool> works;
  auto result = works.get_future();
  state_->thread = std::thread{[state = state_.get(), works = std::move(works)]() mutable {
    state->id = GetCurrentThreadId();
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE); // From now on it can get messages.
    works.set_value(
        RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_ALT | MOD_WIN | MOD_NOREPEAT, VK_ESCAPE) != 0);
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      state->wasPressed = state->wasPressed || message.message == WM_HOTKEY;
    }
  }};
  state_->works = result.get();
}
StopKey::~StopKey() {
  PostThreadMessageW(state_->id, WM_QUIT, 0, 0);
  state_->thread.join();
}
bool StopKey::works() const {
  return state_->works;
}
bool StopKey::wasPressed() {
  return state_->wasPressed.exchange(false);
}

} // namespace input
