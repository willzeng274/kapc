#include "solid.hpp"

#include <desktop/permission.hpp>
#include <desktop/pointer.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <X11/extensions/Xfixes.h>
#include <X11/extensions/dpms.h>
#include <X11/extensions/scrnsaver.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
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
    const auto pixel = static_cast<std::uint32_t>(image->pixels[at]); // Each is in a long.
    pointer.pixels.push_back(withColours(pixel, pixel >> 24));
  }
  return pointer;
}

// ---- power ----

namespace {

void turnOn(Display* const display) {
  XResetScreenSaver(display);
  int firstEvent{};
  int firstError{};
  if (DPMSQueryExtension(display, &firstEvent, &firstError)) {
    DPMSForceLevel(display, DPMSModeOn);
  }
}

} // namespace

void turnScreenOn() {
  if (const OwnedDisplay display{open()}) {
    turnOn(display.get());
    XFlush(display.get());
  }
}

struct StayAwake::State {
  OwnedDisplay display{open()};
};

StayAwake::StayAwake(const bool withScreen) : state_{std::make_unique<State>()} {
  if (auto* const display = state_->display.get()) {
    if (withScreen) {
      turnOn(display);
    }
    // Until the connection to the display is closed.
    XScreenSaverSuspend(display, True);
    XFlush(display);
  }
}
StayAwake::~StayAwake() = default;

// ---- permissions ----

namespace {

// Why X11 cannot be used here. Empty if it can.
std::string whyNoScreen() {
  const char* const wayland = std::getenv("WAYLAND_DISPLAY");
  if (wayland != nullptr && *wayland != '\0') {
    // X11 programs run here too, but they only see each other.
    return "This desktop uses Wayland, which does not work yet. Pick an Xorg session when you "
           "log in.";
  }
  return open() ? "" : "There is no desktop here, or DISPLAY is not set.";
}

} // namespace

std::vector<Need> needs() {
  const auto why = whyNoScreen();
  if (why.empty()) {
    return {}; // X11 lets every program do all of it.
  }
  return {
      {Permission::seeScreen, State::impossible, "Screen", "Lets other devices see this one", why},
      {Permission::useInput, State::impossible, "Mouse and keyboard", "Lets other devices use them",
       why}};
}

bool isAllowed(const Permission permission) {
  return (permission != Permission::seeScreen && permission != Permission::useInput) ||
         whyNoScreen().empty();
}
bool startAsAdministrator() {
  return false;
}

void ask(Permission) {}
void openSettings(Permission) {}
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
