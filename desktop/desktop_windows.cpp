#include "solid.hpp"

#include <desktop/permission.hpp>
#include <desktop/person.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/status.hpp>
#include <desktop/virtual_screen.hpp>
#include <desktop/wifi.hpp>

#include <windows.h>

#include <shellapi.h>
#include <wtsapi32.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>

namespace desktop {

// ---- virtual screen ----

// That needs a driver on Windows.
struct VirtualScreen::State {};
VirtualScreen::VirtualScreen() = default;
VirtualScreen::~VirtualScreen() = default;
bool VirtualScreen::works() const {
  return false;
}
bool hasMonitor() {
  return GetSystemMetrics(SM_CMONITORS) > 0;
}

// ---- pointer ----

namespace {

// Draws the pointer on one colour. Two of these tell how solid it is.
std::vector<std::uint32_t> draw(const HCURSOR cursor, const int width, const int height,
                                const std::uint32_t background) {
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(info.bmiHeader);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height; // The first row is at the top.
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  void* memory = nullptr;
  const HDC context = CreateCompatibleDC(nullptr);
  const HBITMAP bitmap = CreateDIBSection(context, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
  std::vector<std::uint32_t> result(static_cast<std::size_t>(width * height), background);
  if (bitmap != nullptr) {
    const HGDIOBJ before = SelectObject(context, bitmap);
    auto* const pixels = static_cast<std::uint32_t*>(memory);
    std::ranges::copy(result, pixels);
    DrawIconEx(context, 0, 0, cursor, width, height, 0, nullptr, DI_NORMAL);
    GdiFlush();
    std::copy_n(pixels, result.size(), result.begin());
    SelectObject(context, before);
    DeleteObject(bitmap);
  }
  DeleteDC(context);
  return result;
}

} // namespace

std::optional<PointerPlace> pointerPlace() {
  CURSORINFO info{};
  info.cbSize = sizeof(info);
  if (GetCursorInfo(&info) == 0) {
    return std::nullopt;
  }
  return PointerPlace{.x = static_cast<double>(info.ptScreenPos.x),
                      .y = static_cast<double>(info.ptScreenPos.y),
                      .isHidden = info.flags != CURSOR_SHOWING};
}

std::optional<Pointer> currentPointer() {
  CURSORINFO info{};
  info.cbSize = sizeof(info);
  ICONINFO icon{};
  if (GetCursorInfo(&info) == 0 || info.flags != CURSOR_SHOWING ||
      GetIconInfo(info.hCursor, &icon) == 0) {
    return std::nullopt;
  }
  BITMAP mask{};
  GetObjectW(icon.hbmMask, sizeof(mask), &mask);
  const bool isTwoHigh = icon.hbmColor == nullptr; // Black and white ones have two masks.
  DeleteObject(icon.hbmMask);
  DeleteObject(icon.hbmColor);
  Pointer pointer{.width = mask.bmWidth,
                  .height = isTwoHigh ? mask.bmHeight / 2 : mask.bmHeight,
                  .left = static_cast<int>(icon.xHotspot),
                  .top = static_cast<int>(icon.yHotspot),
                  .pixels = {}};
  if (pointer.width <= 0 || pointer.height <= 0) {
    return std::nullopt;
  }
  constexpr std::uint32_t kBlack = 0;
  constexpr std::uint32_t kWhite = 0x00FFFFFF;
  const auto onBlack = draw(info.hCursor, pointer.width, pointer.height, kBlack);
  const auto onWhite = draw(info.hCursor, pointer.width, pointer.height, kWhite);
  for (std::size_t at = 0; at < onBlack.size(); ++at) {
    const auto green = [](const std::uint32_t pixel) {
      return static_cast<int>(pixel >> 8 & 0xFF);
    };
    // Where it is solid both are the same.
    const auto alpha = static_cast<std::uint32_t>(
        std::clamp(255 - (green(onWhite[at]) - green(onBlack[at])), 0, 255));
    pointer.pixels.push_back(withColours(onBlack[at], alpha));
  }
  return pointer;
}

// ---- power ----

void turnScreenOn() {
  // Only input does that. One step and back leaves the pointer where it is.
  for (const LONG step : {1, -1}) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = step;
    input.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &input, sizeof(input));
  }
}

struct StayAwake::State {};
StayAwake::StayAwake(const bool withScreen) {
  SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED |
                          (withScreen ? ES_DISPLAY_REQUIRED : 0));
}
StayAwake::~StayAwake() {
  SetThreadExecutionState(ES_CONTINUOUS);
}

// ---- permissions ----

bool isAllowed(const Permission permission) {
  if (permission != Permission::administrators) {
    return true;
  }
  HANDLE token = nullptr;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) == 0) {
    return false;
  }
  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  const bool isKnown =
      GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) != 0;
  CloseHandle(token);
  return isKnown && elevation.TokenIsElevated != 0;
}

std::vector<Need> needs() {
  return {{Permission::administrators,
           isAllowed(Permission::administrators) ? State::allowed : State::missing, "Administrator",
           "Lets other devices use windows of programs that run as administrator",
           "Without it, other devices see those windows and can do nothing in them.", true}};
}
bool startAsAdministrator() {
  constexpr DWORD kLongest = 32768;
  std::wstring path(kLongest, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), kLongest));
  // What comes after the name of the program, as it was given.
  const std::wstring line{GetCommandLineW()};
  const auto end = line.starts_with(L'"') ? line.find(L'"', 1) + 1 : line.find(L' ');
  const auto arguments = end < line.size() ? line.substr(end) : std::wstring{};
  SHELLEXECUTEINFOW start{};
  start.cbSize = sizeof(start);
  start.lpVerb = L"runas";
  start.lpFile = path.c_str();
  start.lpParameters = arguments.c_str();
  start.nShow = SW_SHOWNORMAL;
  return ShellExecuteExW(&start) != 0;
}

void ask(const Permission permission) {
  if (permission == Permission::administrators && startAsAdministrator()) {
    std::exit(EXIT_SUCCESS);
  }
}
void openSettings(Permission) {}
void onActivate(std::function<void()>) {}
bool hasMicrophoneDevice() {
  return false;
}
bool installMicrophoneDevice() {
  return false;
}

namespace {

constexpr const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kName = L"kapc";

} // namespace

bool startsAtLogin() {
  return RegGetValueW(HKEY_CURRENT_USER, kRun, kName, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ==
         ERROR_SUCCESS;
}

bool setStartsAtLogin(const bool starts) {
  if (!starts) {
    return RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, kName) == ERROR_SUCCESS;
  }
  constexpr DWORD kLongest = 32768;
  std::wstring path(kLongest, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), kLongest));
  const std::wstring command = L"\"" + path + L"\"";
  return RegSetKeyValueW(HKEY_CURRENT_USER, kRun, kName, REG_SZ, command.c_str(),
                         static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) ==
         ERROR_SUCCESS;
}

// ---- status ----

namespace {

std::string systemName() {
  constexpr const wchar_t* kVersion = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
  std::array<wchar_t, 16> build{};
  DWORD size = sizeof(build);
  RegGetValueW(HKEY_LOCAL_MACHINE, kVersion, L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr,
               build.data(), &size);
  constexpr int kFirstOf11 = 22000; // It still calls itself 10 there.
  const int number = _wtoi(build.data());
  return "Windows " + std::string{number >= kFirstOf11 ? "11" : "10"} + " build " +
         std::to_string(number);
}

bool isLocked() {
  LPWSTR found = nullptr;
  DWORD size = 0;
  if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx,
                                  &found, &size) == 0) {
    return false;
  }
  const auto& info = *reinterpret_cast<const WTSINFOEXW*>(found);
  constexpr LONG kLocked = 0; // WTS_SESSIONSTATE_LOCK, which not every header has.
  const bool result = info.Level == 1 && info.Data.WTSInfoExLevel1.SessionFlags == kLocked;
  WTSFreeMemory(found);
  return result;
}

} // namespace

std::optional<Wifi> currentWifi() {
  return {};
}

Status currentStatus() {
  static const auto system = systemName();
  Status status{.system = system, .isLocked = isLocked()};
  SYSTEM_POWER_STATUS power{};
  constexpr BYTE kNoBattery = 128;
  constexpr BYTE kMost = 100; // 255 is for unknown.
  if (GetSystemPowerStatus(&power) != 0 && (power.BatteryFlag & kNoBattery) == 0 &&
      power.BatteryLifePercent <= kMost) {
    status.battery = power.BatteryLifePercent;
    status.isCharging = power.ACLineStatus == 1;
  }
  return status;
}

// ---- the person ----

std::optional<LastInput> lastInput() {
  // Windows only knows when anything was used. Where the mouse is tells what it was.
  struct Seen {
    POINT place{};
    DWORD at{};
    ULONGLONG moved{};
    ULONGLONG pressed{};
  };
  static Seen seen;
  LASTINPUTINFO last{.cbSize = sizeof(LASTINPUTINFO), .dwTime = 0};
  POINT place{};
  if (GetLastInputInfo(&last) == FALSE || GetCursorPos(&place) == FALSE) {
    return std::nullopt;
  }
  const auto now = GetTickCount64();
  const bool isButton =
      std::ranges::any_of(std::array{VK_LBUTTON, VK_RBUTTON, VK_MBUTTON},
                          [](const int key) { return GetAsyncKeyState(key) != 0; });
  if (last.dwTime != seen.at) {
    const bool isMove = place.x != seen.place.x || place.y != seen.place.y;
    (isMove && !isButton ? seen.moved : seen.pressed) = now;
    seen.at = last.dwTime;
    seen.place = place;
  }
  return LastInput{
      .sinceMove = std::chrono::milliseconds{now - seen.moved},
      .sincePress = std::chrono::milliseconds{now - seen.pressed},
      .front = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(GetForegroundWindow()))};
}

} // namespace desktop
