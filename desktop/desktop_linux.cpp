#include <desktop/permission.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <X11/extensions/Xfixes.h>
#include <X11/extensions/dpms.h>
#include <X11/extensions/scrnsaver.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <system_error>

namespace desktop {
namespace {

using OwnedDisplay = std::unique_ptr<Display, int (*)(Display*)>;

OwnedDisplay open() {
  return {XOpenDisplay(nullptr), &XCloseDisplay};
}

} // namespace

// ---- virtual screen ----

// X11 has settings for it, but only with some graphics cards.
struct VirtualScreen::State {};
VirtualScreen::VirtualScreen() = default;
VirtualScreen::~VirtualScreen() = default;
bool VirtualScreen::works() const {
  return false;
}
bool hasMonitor() {
  return open() != nullptr;
}

// ---- pointer ----

std::optional<Pointer> currentPointer() {
  static thread_local const auto display = open();
  int ignored = 0;
  if (!display || XFixesQueryExtension(display.get(), &ignored, &ignored) == False) {
    return std::nullopt;
  }
  const std::unique_ptr<XFixesCursorImage, int (*)(void*)> image{
      XFixesGetCursorImage(display.get()), &XFree};
  if (!image) {
    return std::nullopt;
  }
  Pointer pointer{.width = image->width,
                  .height = image->height,
                  .left = image->xhot,
                  .top = image->yhot,
                  .pixels = {}};
  const auto count = static_cast<std::size_t>(image->width) * image->height;
  for (std::size_t at = 0; at < count; ++at) {
    // Each is in a long, with colours multiplied by how solid they are.
    const auto pixel = static_cast<std::uint32_t>(image->pixels[at]);
    const auto alpha = pixel >> 24;
    std::uint32_t colours = 0;
    for (const unsigned shift : {0U, 8U, 16U}) {
      const auto colour = pixel >> shift & 0xFF;
      colours |= (alpha == 0 ? 0 : std::min(colour * 255 / alpha, 255U)) << shift;
    }
    pointer.pixels.push_back(alpha << 24 | colours);
  }
  return pointer;
}

// ---- power ----

struct StayAwake::State {
  OwnedDisplay display{open()};
};

StayAwake::StayAwake() : state_{std::make_unique<State>()} {
  if (auto* const display = state_->display.get()) {
    XResetScreenSaver(display);
    DPMSForceLevel(display, DPMSModeOn);
    // Until the connection to the display is closed.
    XScreenSaverSuspend(display, True);
    XFlush(display);
  }
}
StayAwake::~StayAwake() = default;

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

namespace fs = std::filesystem;

// Where desktops look for what to start (Desktop Application Autostart, freedesktop.org).
fs::path autostartFile() {
  const char* const config = std::getenv("XDG_CONFIG_HOME");
  const char* const home = std::getenv("HOME");
  const fs::path folder =
      config != nullptr ? fs::path{config} : fs::path{home == nullptr ? "" : home} / ".config";
  return folder / "autostart" / "kapc.desktop";
}

} // namespace

bool startsAtLogin() {
  std::error_code ignored;
  return fs::exists(autostartFile(), ignored);
}

bool setStartsAtLogin(const bool starts) {
  std::error_code error;
  const auto file = autostartFile();
  if (!starts) {
    return fs::remove(file, error);
  }
  fs::create_directories(file.parent_path(), error);
  const auto program = fs::read_symlink("/proc/self/exe", error);
  std::ofstream out{file};
  out << "[Desktop Entry]\nType=Application\nName=kapc\nExec=\"" << program.string() << "\"\n";
  return !error && out.good();
}

} // namespace desktop
