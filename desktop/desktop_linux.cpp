#include "solid.hpp"

#include <desktop/permission.hpp>
#include <desktop/person.hpp>
#include <desktop/pointer.hpp>
#include <desktop/portal.hpp>
#include <desktop/power.hpp>
#include <desktop/status.hpp>
#include <desktop/virtual_screen.hpp>
#include <desktop/wifi.hpp>

#include <X11/extensions/Xfixes.h>
#include <X11/extensions/dpms.h>
#include <X11/extensions/scrnsaver.h>
#undef Status // X11 means int, and we do not.

#include <linux/wireless.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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

std::optional<PointerPlace> pointerPlace() {
  static thread_local const auto display = open();
  // Below Wayland, X11 only knows it while it is over a window of its own.
  if (!display || std::getenv("WAYLAND_DISPLAY") != nullptr) {
    return std::nullopt;
  }
  Window window{};
  int x = 0;
  int y = 0;
  int ignored = 0;
  unsigned buttons = 0;
  if (XQueryPointer(display.get(), DefaultRootWindow(display.get()), &window, &window, &x, &y,
                    &ignored, &ignored, &buttons) == False) {
    return std::nullopt;
  }
  return PointerPlace{.x = static_cast<double>(x), .y = static_cast<double>(y)};
}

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

// By us, which X11 takes for someone who did something. So lastInput has to know it.
std::atomic<std::chrono::steady_clock::time_point> wokenAt{};

void turnOn(Display* const display) {
  XResetScreenSaver(display);
  wokenAt = std::chrono::steady_clock::now();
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

Need needFor(const Permission permission, const State state, std::string help) {
  const bool isScreen = permission == Permission::seeScreen;
  return {.permission = permission,
          .state = state,
          .name = isScreen ? "Screen" : "Mouse and keyboard",
          .why = isScreen ? "Lets other devices see this one" : "Lets other devices use them",
          .help = std::move(help)};
}

} // namespace

std::vector<Need> needs() {
  constexpr Permission kBoth[]{Permission::seeScreen, Permission::useInput};
  std::vector<Need> all;
  if (usesWayland()) {
    for (const auto permission : kBoth) {
      std::string help = "If the desktop asks, say yes. After a no, start this again to be asked "
                         "again.";
      if (permission == Permission::useInput) {
        help += " On GNOME, switch on Allow Remote Interaction there.";
      }
      all.push_back(needFor(permission, isAllowed(permission) ? State::allowed : State::missing,
                            std::move(help)));
    }
  } else if (!open()) {
    for (const auto permission : kBoth) {
      all.push_back(needFor(permission, State::impossible,
                            "There is no desktop here, or DISPLAY is not set."));
    }
  }
  return all; // X11 lets every program do all of it.
}

bool isAllowed(const Permission permission) {
  if (permission != Permission::seeScreen && permission != Permission::useInput) {
    return true;
  }
  if (!usesWayland()) {
    return open() != nullptr;
  }
  auto& portal = Portal::shared();
  return permission == Permission::useInput ? portal.usesInput()
                                            : portal.state() == Portal::State::open;
}
bool startAsAdministrator() {
  return false;
}

void ask(const Permission permission) {
  if (!usesWayland()) {
    return;
  }
  if (permission == Permission::useInput) {
    Portal::shared().askForInput();
  } else {
    Portal::shared().askForScreen();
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

// ---- status ----

namespace {

std::string systemName() {
  constexpr std::string_view kName = "PRETTY_NAME=";
  std::ifstream file{"/etc/os-release"};
  for (std::string line; std::getline(file, line);) {
    if (line.starts_with(kName)) {
      auto name = line.substr(kName.size());
      std::erase(name, '"');
      return name;
    }
  }
  return "Linux";
}

void addBattery(Status& status) {
  std::error_code ignored;
  for (const auto& supply : fs::directory_iterator{"/sys/class/power_supply", ignored}) {
    const auto read = [&](const char* const name) {
      std::string value;
      std::ifstream{supply.path() / name} >> value;
      return value;
    };
    // Mice and keyboards have some too, but do not run the computer.
    if (read("type") != "Battery" || read("scope") == "Device") {
      continue;
    }
    if (const auto left = read("capacity"); !left.empty()) {
      status.battery = std::atoi(left.c_str());
      status.isCharging = read("status") != "Discharging";
    }
  }
}

} // namespace

std::optional<Wifi> currentWifi() {
  std::ifstream routes{"/proc/net/route"};
  std::string name;
  for (std::string line; name.empty() && std::getline(routes, line);) {
    std::istringstream words{line};
    std::string each;
    std::string to;
    words >> each >> to;
    if (to == "00000000") { // To the internet.
      name = each;
    }
  }
  iwreq request{};
  const int question = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (name.empty() || name.size() >= sizeof(request.ifr_name) || question < 0) {
    close(question);
    return {};
  }
  std::ranges::copy(name, request.ifr_name);
  const bool isWifi = ioctl(question, SIOCGIWFREQ, &request) == 0;
  close(question);
  if (!isWifi) {
    return {};
  }
  const double gigahertz = request.u.freq.m * std::pow(10.0, request.u.freq.e) / 1e9;
  constexpr double kFromSix = 5.925; // Where the band of 6 GHz begins.
  return Wifi{.gigahertz = gigahertz >= kFromSix ? 6 : static_cast<int>(gigahertz)};
}

Status currentStatus() {
  static const auto system = systemName();
  Status status{.system = system, .isLocked = isSessionLocked()};
  addBattery(status);
  return status;
}

// ---- the person ----

std::optional<LastInput> lastInput() {
  // Only X11 tells. Windows have no numbers there that elements::Reader would know, so front stays
  // empty, and only what someone does with the mouse of the person has to stop for them.
  struct Seen {
    OwnedDisplay display{open()};
    std::optional<std::pair<int, int>> place{}; // Where it is at first says nothing.
    std::chrono::steady_clock::time_point moved{};
  };
  static Seen seen;
  auto* const display = seen.display.get();
  const std::unique_ptr<XScreenSaverInfo, int (*)(void*)> info{
      display == nullptr ? nullptr : XScreenSaverAllocInfo(), XFree};
  if (!info || usesWayland() ||
      XScreenSaverQueryInfo(display, DefaultRootWindow(display), info.get()) == 0) {
    return std::nullopt;
  }
  Window root{};
  Window child{};
  int x{};
  int y{};
  int unused{};
  unsigned buttons{};
  XQueryPointer(display, DefaultRootWindow(display), &root, &child, &x, &y, &unused, &unused,
                &buttons);
  const auto now = std::chrono::steady_clock::now();
  if (const auto before = std::exchange(seen.place, std::pair{x, y});
      before && before != seen.place) {
    seen.moved = now;
  }
  const std::chrono::milliseconds idle{info->idle};
  const auto sinceMove = std::chrono::duration_cast<std::chrono::milliseconds>(now - seen.moved);
  // Both are asked one after the other, and the server can be busy.
  constexpr std::chrono::milliseconds kSame{200};
  // What was no move was a key or a button, or it was us who woke the screen.
  static auto pressed = now - std::chrono::hours{1}; // Long ago.
  const bool wasUs = std::chrono::abs(now - idle - wokenAt.load()) < kSame;
  if ((idle + kSame < sinceMove && !wasUs) || buttons != 0) {
    pressed = now - idle;
  }
  return LastInput{.sinceMove = sinceMove,
                   .sincePress =
                       std::chrono::duration_cast<std::chrono::milliseconds>(now - pressed)};
}

} // namespace desktop
