#include "own_desktop_linux.hpp"

#include <elements/elements.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>
#include <vector>

#include <csignal>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace behind {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using elements::Problem;

std::atomic<bool> isStarted{};

std::string fromEnvironment(const char* const name, const char* const otherwise) {
  const char* const value = std::getenv(name);
  return value == nullptr || *value == '\0' ? otherwise : value;
}

std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(),
                         [](const unsigned char letter) { return std::tolower(letter); });
  return text;
}

// For a shell.
std::string quoted(const std::string& text) {
  std::string result = "'";
  for (const char letter : text) {
    result += letter == '\'' ? std::string{"'\\''"} : std::string{letter};
  }
  return result + "'";
}

std::vector<fs::path> menuFolders() {
  std::vector<fs::path> folders{fs::path{
      fromEnvironment("XDG_DATA_HOME", (fromEnvironment("HOME", "") + "/.local/share").c_str())}};
  std::istringstream all{fromEnvironment("XDG_DATA_DIRS", "/usr/local/share:/usr/share")};
  for (std::string folder; std::getline(all, folder, ':');) {
    folders.emplace_back(folder);
  }
  return folders;
}

// From https://specifications.freedesktop.org/desktop-entry-spec
struct Entry {
  std::string name;
  std::string command;
};
Entry readEntry(const fs::path& file) {
  Entry entry;
  std::ifstream lines{file};
  bool isMain = false;
  for (std::string line; std::getline(lines, line);) {
    if (line.starts_with('[')) {
      isMain = line == "[Desktop Entry]";
    } else if (isMain && line.starts_with("Name=")) {
      entry.name = line.substr(line.find('=') + 1);
    } else if (isMain && line.starts_with("Exec=")) {
      entry.command = line.substr(line.find('=') + 1);
    }
  }
  return entry;
}

// Puts it where the app wants it, or at the end.
std::string fill(const std::string& command, const std::string& what) {
  std::string result;
  bool hasPlace = false;
  for (std::size_t at = 0; at < command.size(); ++at) {
    if (command[at] != '%' || at + 1 == command.size()) {
      result += command[at];
      continue;
    }
    const char field = command[++at];
    if (field == '%') {
      result += '%';
    } else if (std::string_view{"fFuU"}.find(field) != std::string_view::npos && !what.empty()) {
      result += quoted(what);
      hasPlace = true;
    }
  }
  return hasPlace || what.empty() ? result : result + " " + quoted(what);
}

} // namespace

std::string commandFor(const std::string& app, const std::string& what) {
  if (app.empty()) {
    return "xdg-open " + quoted(what);
  }
  const auto wanted = lower(app);
  for (const auto& folder : menuFolders()) {
    std::error_code none;
    for (const auto& file : fs::directory_iterator{folder / "applications", none}) {
      if (file.path().extension() != ".desktop") {
        continue;
      }
      const auto entry = readEntry(file.path());
      if (!entry.command.empty() &&
          (lower(entry.name) == wanted || lower(file.path().stem().string()) == wanted)) {
        return fill(entry.command, what);
      }
    }
  }
  std::istringstream folders{fromEnvironment("PATH", "/usr/local/bin:/usr/bin:/bin")};
  for (std::string folder; std::getline(folders, folder, ':');) {
    const auto file = fs::path{folder} / app;
    if (app.find('/') == std::string::npos && access(file.c_str(), X_OK) == 0) {
      return fill(quoted(app), what);
    }
  }
  throw Problem{"there is no such app"};
}

bool OwnDesktop::isRunning() {
  return isStarted;
}

OwnDesktop& OwnDesktop::shared() {
  static std::mutex mutex;
  static std::unique_ptr<OwnDesktop> desktop;
  const std::scoped_lock lock{mutex};
  if (desktop && waitpid(desktop->process_, nullptr, WNOHANG) != 0) {
    desktop->process_ = 0; // It ended, so this makes a new one.
    isStarted = false;
    desktop.reset();
  }
  if (!desktop) {
    desktop.reset(new OwnDesktop{});
    isStarted = true;
  }
  return *desktop;
}

OwnDesktop::OwnDesktop() {
  folder_ = (fs::temp_directory_path() / "kapc-XXXXXX").string();
  if (mkdtemp(folder_.data()) == nullptr) {
    throw Problem{"there is no place for its files"};
  }
  const auto told = folder_ + "/address";
  // One window fills it, and the others wait behind that.
  std::ofstream{folder_ + "/config"} << "output HEADLESS-1 resolution 1440x900\n"
                                     << "workspace_layout tabbed\n"
                                     << "default_border none\n"
                                     << "focus_on_window_activation focus\n"
                                     << "exec echo \"$WAYLAND_DISPLAY $SWAYSOCK\" > " << told
                                     << ".new && mv " << told << ".new " << told << "\n";
  const auto config = folder_ + "/config";
  const auto parent = getpid();
  process_ = fork();
  if (process_ == 0) {
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != parent) {
      _exit(EXIT_FAILURE);
    }
    setpgid(0, 0); // Whatever stops this program from a terminal is not for its apps.
    for (const auto* const name : {"WAYLAND_DISPLAY", "DISPLAY", "SWAYSOCK", "I3SOCK"}) {
      unsetenv(name);
    }
    setenv("WLR_BACKENDS", "headless", 1);
    setenv("WLR_LIBINPUT_NO_DEVICES", "1", 1);
    setenv("WLR_RENDERER", "pixman", 1); // There may be no graphics card.
    // Or apps do not say what is in them.
    setenv("ACCESSIBILITY_ENABLED", "1", 1);
    setenv("QT_LINUX_ACCESSIBILITY_ALWAYS_ON", "1", 1);
    setenv("QT_QPA_PLATFORM", "wayland;xcb", 1);
    setenv("MOZ_ENABLE_WAYLAND", "1", 1);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
    setenv("XDG_CURRENT_DESKTOP", "sway", 1);
    execlp("sway", "sway", "--unsupported-gpu", "--config", config.c_str(), nullptr);
    _exit(EXIT_FAILURE);
  }
  // A computer that has just started is slow. Without an answer it would wait forever.
  constexpr auto kPatience = 10s;
  for (const auto end = std::chrono::steady_clock::now() + kPatience;
       process_ > 0 && std::chrono::steady_clock::now() < end;) {
    if (std::ifstream file{told}; file >> address_.display >> address_.socket) {
      return;
    }
    if (waitpid(process_, nullptr, WNOHANG) != 0) {
      process_ = 0;
      break;
    }
    std::this_thread::sleep_for(20ms); // Starting takes longer than that anyway.
  }
  const bool isMissing = process_ == 0;
  if (process_ > 0) {
    kill(process_, SIGTERM);
    waitpid(process_, nullptr, 0);
  }
  std::error_code none;
  fs::remove_all(folder_, none);
  throw Problem{isMissing ? "apps for programs need Sway on this computer, so install the package "
                            "sway. Nobody has to use it"
                          : "its desktop did not start"};
}

OwnDesktop::~OwnDesktop() {
  if (process_ > 0) {
    kill(process_, SIGTERM);
    waitpid(process_, nullptr, 0);
  }
  std::error_code none;
  fs::remove_all(folder_, none);
}

} // namespace behind
