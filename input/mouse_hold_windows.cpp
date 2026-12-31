#include <input/mouse_hold.hpp>

#include <utility>

#include <windows.h>

namespace input {

// Windows sends how far the mouse itself moved to a window that asks for it.
struct MouseHold::State {
  OnMove onMove;
  HWND window{};

  static LRESULT CALLBACK onMessage(const HWND window, const UINT message, const WPARAM first,
                                    const LPARAM second) {
    auto* const state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_INPUT && state != nullptr) {
      RAWINPUT input{};
      UINT size = sizeof(input);
      const auto read = GetRawInputData(reinterpret_cast<HRAWINPUT>(second), RID_INPUT, &input,
                                        &size, sizeof(RAWINPUTHEADER));
      const auto& mouse = input.data.mouse;
      if (read != static_cast<UINT>(-1) && input.header.dwType == RIM_TYPEMOUSE &&
          (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0 && (mouse.lLastX != 0 || mouse.lLastY != 0)) {
        state->onMove(mouse.lLastX, mouse.lLastY);
      }
    }
    return DefWindowProcW(window, message, first, second);
  }

  void listen(const DWORD how, const HWND target) const {
    // From the tables of USB for devices that people use.
    constexpr USHORT kGeneric = 1;
    constexpr USHORT kMouse = 2;
    const RAWINPUTDEVICE mouse{
        .usUsagePage = kGeneric, .usUsage = kMouse, .dwFlags = how, .hwndTarget = target};
    RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
  }
};

MouseHold::MouseHold(const double x, const double y, OnMove onMove)
    : state_{std::make_unique<State>(State{.onMove = std::move(onMove)})} {
  constexpr const wchar_t* kName = L"kapc mouse";
  WNDCLASSW kind{};
  kind.lpfnWndProc = &State::onMessage;
  kind.hInstance = GetModuleHandleW(nullptr);
  kind.lpszClassName = kName;
  RegisterClassW(&kind); // Fails the second time, when it is there already.
  state_->window = CreateWindowExW(0, kName, kName, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                   kind.hInstance, nullptr);
  SetWindowLongPtrW(state_->window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state_.get()));
  const auto left = static_cast<LONG>(x);
  const auto top = static_cast<LONG>(y);
  SetCursorPos(left, top);
  const RECT place{.left = left, .top = top, .right = left + 1, .bottom = top + 1};
  ClipCursor(&place);
  state_->listen(RIDEV_INPUTSINK, state_->window);
}

MouseHold::~MouseHold() {
  state_->listen(RIDEV_REMOVE, nullptr);
  ClipCursor(nullptr);
  SetWindowLongPtrW(state_->window, GWLP_USERDATA, 0);
  DestroyWindow(state_->window);
}

bool MouseHold::isPossible() {
  return true;
}

} // namespace input
