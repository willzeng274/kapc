#include "timing.hpp"

#include <behind/behind.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include <windows.h>
#include <windowsx.h>

#include <shellapi.h>

namespace behind {
namespace {

using namespace std::chrono_literals;
using elements::Problem;
using input::Button;

void check(const BOOL worked) {
  if (worked == FALSE) {
    throw Problem{GetLastError() == ERROR_ACCESS_DENIED
                      ? "this window is of an administrator, and Windows lets nobody else use it"
                      : "there is no such window any more"};
  }
}

HWND toHandle(const std::uint32_t window) {
  auto* const handle = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(window));
  check(IsWindow(handle));
  return handle;
}

struct Messages {
  UINT down;
  UINT up;
  WPARAM held;
};
Messages messagesOf(const Button button) {
  switch (button) {
  case Button::right:
    return {WM_RBUTTONDOWN, WM_RBUTTONUP, MK_RBUTTON};
  case Button::middle:
    return {WM_MBUTTONDOWN, WM_MBUTTONUP, MK_MBUTTON};
  default:
    return {WM_LBUTTONDOWN, WM_LBUTTONUP, MK_LBUTTON};
  }
}

// Windows sends what the mouse does as messages, and anyone may send the same.
class Messenger final : public Hands {
public:
  video::Picture picture(const elements::Window& window) override {
    auto* const handle = toHandle(window.id);
    RECT place{};
    check(GetWindowRect(handle, &place));
    const video::Size size{place.right - place.left, place.bottom - place.top};
    if (size.width <= 0 || size.height <= 0) {
      throw Problem{"this window has no size"};
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size.width;
    info.bmiHeader.biHeight = -size.height; // From the top.
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    auto* const memory = CreateCompatibleDC(nullptr);
    auto* const bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto* const before = SelectObject(memory, bitmap);
    constexpr UINT kWithGraphics = 2; // PW_RENDERFULLCONTENT, for what the graphics card draws.
    const bool worked = bitmap != nullptr && PrintWindow(handle, memory, kWithGraphics) != FALSE;
    GdiFlush();
    std::vector<std::uint32_t> pixels;
    if (worked) {
      const auto* const first = static_cast<const std::uint32_t*>(bits);
      pixels.assign(first, first + static_cast<std::size_t>(size.width) *
                                       static_cast<std::size_t>(size.height));
      std::ranges::for_each(pixels, [](std::uint32_t& pixel) { pixel |= 0xFF000000; });
    }
    SelectObject(memory, before);
    DeleteObject(bitmap);
    DeleteDC(memory);
    if (!worked) {
      throw Problem{"there is no picture of this window"};
    }
    return video::fromPixels(pixels, size);
  }

  void click(const elements::Window& window, const Place& at, const Button button,
             const int times) override {
    const auto target = find(window.id, at);
    const auto messages = messagesOf(button);
    send(target, WM_MOUSEMOVE, 0);
    for (int time = 1; time <= times; ++time) {
      // Double clicks have a message of their own, right after those of a click.
      const UINT down =
          time == 2 ? messages.down + (WM_LBUTTONDBLCLK - WM_LBUTTONDOWN) : messages.down;
      send(target, down, messages.held);
      std::this_thread::sleep_for(kHold);
      send(target, messages.up, 0);
      std::this_thread::sleep_for(kHold);
    }
  }

  void point(const elements::Window& window, const Place& at) override {
    send(find(window.id, at), WM_MOUSEMOVE, 0);
  }

  void drag(const elements::Window& window, const Place& from, const Place& to) override {
    auto target = find(window.id, from);
    send(target, WM_MOUSEMOVE, 0);
    send(target, WM_LBUTTONDOWN, MK_LBUTTON);
    for (int step = 1; step <= kDragSteps; ++step) {
      std::this_thread::sleep_for(kFrame);
      const double part = static_cast<double>(step) / kDragSteps;
      // The one where it began gets all of it, as with a real mouse.
      target.place = placeIn(target.handle, window.id,
                             {std::lerp(from.x, to.x, part), std::lerp(from.y, to.y, part)});
      send(target, WM_MOUSEMOVE, MK_LBUTTON);
    }
    send(target, WM_LBUTTONUP, 0);
  }

  void scroll(const elements::Window& window, const Place& at, const int right,
              const int down) override {
    const auto target = find(window.id, at);
    POINT place = target.place;
    ClientToScreen(target.handle, &place);
    const auto turn = [&](const UINT message, const int steps) {
      if (steps != 0) {
        check(PostMessageW(target.handle, message,
                           MAKEWPARAM(0, static_cast<WORD>(static_cast<short>(steps))),
                           MAKELPARAM(place.x, place.y)));
      }
    };
    turn(WM_MOUSEWHEEL, -down); // Up is positive.
    turn(WM_MOUSEHWHEEL, right);
  }

  void press(const elements::Window& window, const std::vector<input::Key>& keys) override {
    if (keys.size() != 1 || input::isModifier(keys.front())) {
      throw Problem{"keys together only work in the window in front, so bring it there"};
    }
    auto* const handle = keyboardIn(window.id);
    const auto code = input::toCode(keys.front());
    const auto key = code ? MapVirtualKeyW(static_cast<UINT>(*code), MAPVK_VSC_TO_VK_EX) : 0;
    if (key == 0) {
      throw Problem{"this key is not for a window"};
    }
    // Pressed once, and the code of the key in the third byte.
    const LPARAM about = 1 | static_cast<LPARAM>(*code & 0xFF) << 16;
    constexpr LPARAM kUp = 0xC0000000;
    check(PostMessageW(handle, WM_KEYDOWN, key, about));
    std::this_thread::sleep_for(kHold);
    check(PostMessageW(handle, WM_KEYUP, key, about | kUp));
  }

  void write(const elements::Window& window, const std::string& text) override {
    auto* const handle = keyboardIn(window.id);
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring letters(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), letters.data(),
                        size);
    for (const wchar_t letter : letters) {
      check(PostMessageW(handle, WM_CHAR, letter == L'\n' ? L'\r' : letter, 1));
    }
  }

  void open(const std::string& app, const std::string& what) override {
    const auto wide = [](const std::string& text) {
      const int size =
          MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
      std::wstring result(static_cast<std::size_t>(size), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                          size);
      return result;
    };
    const auto file = wide(app.empty() ? what : app);
    const auto with = L"\"" + wide(what) + L"\"";
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI;
    info.lpFile = file.c_str();
    info.lpParameters = app.empty() || what.empty() ? nullptr : with.c_str();
    info.nShow = SW_SHOWNOACTIVATE;
    if (ShellExecuteExW(&info) == FALSE) {
      throw Problem{"there is no such app, or nothing that opens this"};
    }
  }

private:
  struct Target {
    HWND handle{};
    POINT place{}; // In what is inside its frame.
  };

  static POINT onScreen(const std::uint32_t window, const Place& at) {
    RECT place{};
    check(GetWindowRect(toHandle(window), &place));
    return {place.left + std::lround(at.x * (place.right - place.left)),
            place.top + std::lround(at.y * (place.bottom - place.top))};
  }
  static POINT placeIn(HWND handle, const std::uint32_t window, const Place& at) {
    auto place = onScreen(window, at);
    ScreenToClient(handle, &place);
    return place;
  }

  // The innermost window there, because each button can be one.
  static Target find(const std::uint32_t window, const Place& at) {
    auto* handle = toHandle(window);
    for (;;) {
      const auto place = placeIn(handle, window, at);
      auto* const child =
          ChildWindowFromPointEx(handle, place, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
      if (child == nullptr || child == handle) {
        return {handle, place};
      }
      handle = child;
    }
  }

  // Where its program would send keys.
  static HWND keyboardIn(const std::uint32_t window) {
    auto* const handle = toHandle(window);
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    GetGUIThreadInfo(GetWindowThreadProcessId(handle, nullptr), &info);
    return info.hwndFocus != nullptr && IsChild(handle, info.hwndFocus) != FALSE ? info.hwndFocus
                                                                                 : handle;
  }

  static void send(const Target& target, const UINT message, const WPARAM held) {
    check(PostMessageW(target.handle, message, held, MAKELPARAM(target.place.x, target.place.y)));
  }
};

} // namespace

std::unique_ptr<Hands> Hands::make() {
  return std::make_unique<Messenger>();
}

} // namespace behind
