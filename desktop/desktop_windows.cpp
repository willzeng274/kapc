#include <desktop/permission.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <windows.h>

#include <algorithm>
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
    std::uint32_t colours = 0;
    for (const unsigned shift : {0U, 8U, 16U}) {
      const auto colour = onBlack[at] >> shift & 0xFF;
      colours |= (alpha == 0 ? 0 : std::min(colour * 255 / alpha, std::uint32_t{255})) << shift;
    }
    pointer.pixels.push_back(alpha << 24 | colours);
  }
  return pointer;
}

// ---- power ----

struct StayAwake::State {};
StayAwake::StayAwake() {
  SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
}
StayAwake::~StayAwake() {
  SetThreadExecutionState(ES_CONTINUOUS);
}

// ---- permissions ----

bool isAllowed(Permission) {
  return true;
}
void ask(Permission) {}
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

} // namespace desktop
