#include "update.hpp"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <array>
#include <climits>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

extern char** environ;

namespace kaplet {
namespace {

namespace fs = std::filesystem;

void run(std::vector<std::string> words) {
  std::vector<char*> arguments;
  for (auto& word : words) {
    arguments.push_back(word.data());
  }
  arguments.push_back(nullptr);
  pid_t started{};
  int status{};
  if (posix_spawnp(&started, arguments[0], nullptr, nullptr, arguments.data(), environ) != 0 ||
      waitpid(started, &status, 0) != started || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    throw std::runtime_error{words[0] + " did not work"};
  }
}

#ifdef __APPLE__
// The app that this program is in.
fs::path app() {
  std::array<char, PATH_MAX> path{};
  auto size = static_cast<std::uint32_t>(path.size());
  _NSGetExecutablePath(path.data(), &size);
  return fs::canonical(path.data()).parent_path().parent_path().parent_path();
}
#endif

} // namespace

#ifdef __APPLE__
std::string_view kind() {
#ifdef __aarch64__
  return "macos-arm64";
#else
  return {};
#endif
}

bool wasReplaced() {
  return false;
}
bool canUpdateAlone() {
  return app().extension() == ".app"; // Not one that someone built.
}

void install(const fs::path& file) {
  const auto place = app();
  if (place.extension() != ".app") {
    throw std::runtime_error{"this kaplet was built here, so build the new one too"};
  }
  // Next to it, because only there it can take its place in one step.
  auto fresh = place;
  fresh += ".new";
  auto old = place;
  old += ".old";
  fs::remove_all(fresh);
  fs::remove_all(old);
  run({"ditto", "-x", "-k", file.string(), fresh.string()});
  // Without the same signature, macOS would ask for every permission again.
  run({"codesign", "--verify", "--deep", "--strict",
       "-R=anchor apple generic and certificate leaf[subject.OU] = \"7DLZ5L7CDM\"",
       (fresh / "kaplet.app").string()});
  fs::rename(place, old);
  try {
    fs::rename(fresh / "kaplet.app", place);
  } catch (const fs::filesystem_error&) {
    fs::rename(old, place);
    throw;
  }
  fs::remove_all(fresh);
  fs::remove_all(old);
}
#else
std::string_view kind() {
#ifdef __aarch64__
  return "linux-arm64";
#else
  return "linux-x64";
#endif
}

bool wasReplaced() {
  std::error_code error;
  const auto own = fs::read_symlink("/proc/self/exe", error).string();
  return !error && own.ends_with(" (deleted)");
}
bool canUpdateAlone() {
  return geteuid() == 0; // As the service that comes with the package.
}

void install(const fs::path& file) {
  if (!fs::exists("/usr/bin/apt-get")) {
    throw std::runtime_error{"only Debian and systems like it can be updated this way"};
  }
  std::vector<std::string> words{"apt-get", "install", "--yes", file.string()};
  if (geteuid() != 0) {
    // Asks for the password in the terminal, or in a window if there is none.
    words.insert(words.begin(), isatty(STDIN_FILENO) != 0 ? "sudo" : "pkexec");
  }
  run(std::move(words));
}
#endif

} // namespace kaplet
