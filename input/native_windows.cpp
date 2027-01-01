#include "windows.hpp"
#include <input/native.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace input {
namespace {

void send(const INPUT& event) {
  INPUT copy = event;
  SendInput(1, &copy, sizeof(copy));
}

void sendMouse(const DWORD flags, const DWORD data = 0, const LONG x = 0, const LONG y = 0) {
  INPUT event{};
  event.type = INPUT_MOUSE;
  event.mi.dwFlags = flags;
  event.mi.mouseData = data;
  event.mi.dx = x;
  event.mi.dy = y;
  send(event);
}

class Windows final : public Injector::Native {
public:
  void move(const double x, const double y, const std::set<Button>&) override {
    // The whole desktop, with all its screens, is 65536 wide and high.
    const auto scaled = [](const double at, const int start, const int size) {
      constexpr double kWhole = 65536; // As Windows counts.
      const double middle = (std::floor(at) - start + 0.5) * kWhole / std::max(size, 1);
      return static_cast<LONG>(std::clamp(middle, 0.0, kWhole - 1));
    };
    sendMouse(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK, 0,
              scaled(x, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN)),
              scaled(y, GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN)));
  }

  void moveBy(const int right, const int down, const std::set<Button>&) override {
    sendMouse(MOUSEEVENTF_MOVE, 0, right, down);
  }

  void button(const Button button, const bool down, int) override {
    switch (button) {
    case Button::left:
      return sendMouse(down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
    case Button::right:
      return sendMouse(down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP);
    case Button::middle:
      return sendMouse(down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP);
    case Button::back:
    case Button::forward:
      return sendMouse(down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP,
                       button == Button::back ? XBUTTON1 : XBUTTON2);
    }
  }

  void scroll(const int right, const int down, bool) override {
    static_assert(kScrollStep == WHEEL_DELTA);
    if (down != 0) {
      sendMouse(MOUSEEVENTF_WHEEL, static_cast<DWORD>(-down));
    }
    if (right != 0) {
      sendMouse(MOUSEEVENTF_HWHEEL, static_cast<DWORD>(right));
    }
  }

  void write(const std::string& text) override {
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring letters(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), letters.data(),
                        size);
    for (const auto letter : letters) {
      for (const DWORD up : {DWORD{0}, DWORD{KEYEVENTF_KEYUP}}) {
        INPUT event{};
        event.type = INPUT_KEYBOARD;
        event.ki.wScan = static_cast<WORD>(letter);
        event.ki.dwFlags = KEYEVENTF_UNICODE | up;
        event.ki.dwExtraInfo = kFromUs;
        send(event);
      }
    }
  }

  void setLocks(const Locks& locks) override {
    const auto now = *currentLocks();
    constexpr int kCaps = 0x3A;
    constexpr int kNum = 0x45;
    for (const auto [differs, code] :
         {std::pair{locks.caps != now.caps, kCaps}, std::pair{locks.num != now.num, kNum}}) {
      if (differs) {
        key(code, {}, true, false);
        key(code, {}, false, false);
      }
    }
  }

  void key(const int code, Key, const bool down, bool) override {
    INPUT event{};
    event.type = INPUT_KEYBOARD;
    // Num Lock and Pause share a code, and Pause is three on a real keyboard, which nobody can
    // send. So these two go by name.
    constexpr int kNum = 0x45;
    constexpr int kPause = kExtended | kNum;
    if (code == kNum || code == kPause) {
      event.ki.wVk = code == kNum ? VK_NUMLOCK : VK_PAUSE;
      event.ki.wScan = kNum;
      event.ki.dwFlags =
          (code == kNum ? KEYEVENTF_EXTENDEDKEY : 0U) | (down ? 0U : KEYEVENTF_KEYUP);
      event.ki.dwExtraInfo = kFromUs;
      return send(event);
    }
    event.ki.wScan = static_cast<WORD>(code & ~kExtended);
    event.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0U : KEYEVENTF_KEYUP) |
                       ((code & kExtended) != 0 ? KEYEVENTF_EXTENDEDKEY : 0U);
    event.ki.dwExtraInfo = kFromUs;
    send(event);
  }
};

} // namespace

std::optional<Locks> currentLocks() {
  // What this thread knows of the keyboard only follows once it looks for messages.
  MSG message;
  PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
  const auto isOn = [](const int key) { return (GetKeyState(key) & 1) != 0; };
  return Locks{.caps = isOn(VK_CAPITAL), .num = isOn(VK_NUMLOCK)};
}

std::unique_ptr<Injector::Native> Injector::Native::make() {
  return std::make_unique<Windows>();
}

} // namespace input
