#include "windows.hpp"

#include <input/key_grab.hpp>

#include <future>
#include <set>
#include <thread>

namespace input {

// Qt cannot do this. The Windows key and Alt+Tab never reach a window.
struct KeyGrab::State {
  OnKey onKey;
  bool works{};
  DWORD id{};
  std::set<int> down{}; // What went down before belongs to this computer until it is let go.
  std::thread thread{};

  // Windows says nothing about whom a call is for, only on which thread it comes.
  static thread_local State* here;

  static LRESULT CALLBACK onEvent(const int code, const WPARAM what, const LPARAM event) {
    const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(event);
    return code == HC_ACTION && here->take(key) ? 1 : CallNextHookEx(nullptr, code, what, event);
  }

  bool take(const KBDLLHOOKSTRUCT& event) {
    if (event.dwExtraInfo == kFromUs) {
      return false;
    }
    // Right Alt comes with a Control that nobody pressed on many European keyboards.
    constexpr DWORD kNotPressed = 0x200;
    if ((event.scanCode & kNotPressed) != 0) {
      return true;
    }
    // Some keyboards and programs press keys without a scan code, such as those for volume.
    const auto scan =
        event.scanCode != 0 ? event.scanCode : MapVirtualKeyW(event.vkCode, MAPVK_VK_TO_VSC_EX);
    const bool isExtended = (event.flags & LLKHF_EXTENDED) != 0 || (scan & kExtended) == kExtended;
    const int code = codeOfHook(scan & 0xFF, event.vkCode, isExtended);
    const auto key = toKey(code);
    if (!key) {
      return false;
    }
    const bool isDown = (event.flags & LLKHF_UP) == 0;
    if (!isDown && down.erase(code) == 0) {
      return false;
    }
    if (isDown) {
      down.insert(code);
    }
    onKey(*key, isDown);
    return true;
  }
};

thread_local KeyGrab::State* KeyGrab::State::here{};

KeyGrab::KeyGrab(OnKey onKey, OnSwipe)
    : state_{std::make_unique<State>(State{.onKey = std::move(onKey)})} {
  std::promise<bool> works;
  auto result = works.get_future();
  state_->thread = std::thread{[state = state_.get(), works = std::move(works)]() mutable {
    State::here = state;
    state->id = GetCurrentThreadId();
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE); // From now on it can get messages.
    auto* const hook =
        SetWindowsHookExW(WH_KEYBOARD_LL, &State::onEvent, GetModuleHandleW(nullptr), 0);
    works.set_value(hook != nullptr);
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    }
    if (hook != nullptr) {
      UnhookWindowsHookEx(hook);
    }
  }};
  state_->works = result.get();
}

KeyGrab::~KeyGrab() {
  PostThreadMessageW(state_->id, WM_QUIT, 0, 0);
  state_->thread.join();
}

bool KeyGrab::works() const {
  return state_->works;
}

} // namespace input
