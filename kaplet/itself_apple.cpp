#include "itself.hpp"

#include <crt_externs.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <climits>
#include <cstdint>
#include <optional>
#include <string>

namespace kaplet {
namespace {

// Apple does not document these two, but debuggers and browsers use them. Without them
// everything works, only the terminal is asked for.
using Responsible = pid_t (*)(pid_t);
using Disclaim = int (*)(posix_spawnattr_t*, int);

using Path = std::array<char, PATH_MAX>;

Path ownPath() {
  Path path{};
  auto size = static_cast<std::uint32_t>(path.size());
  _NSGetExecutablePath(path.data(), &size);
  return path;
}

// Starts this program in its own name. Nothing if that is not possible.
std::optional<pid_t> start(char** const arguments, const short flags) {
  const auto disclaim =
      reinterpret_cast<Disclaim>(dlsym(RTLD_DEFAULT, "responsibility_spawnattrs_setdisclaim"));
  if (disclaim == nullptr) {
    return std::nullopt;
  }
  posix_spawnattr_t attributes{};
  posix_spawnattr_init(&attributes);
  posix_spawnattr_setflags(&attributes, flags);
  disclaim(&attributes, 1);
  pid_t started{};
  const int failed =
      posix_spawn(&started, ownPath().data(), nullptr, &attributes, arguments, *_NSGetEnviron());
  posix_spawnattr_destroy(&attributes);
  return failed == 0 ? std::optional{started} : std::nullopt;
}

} // namespace

void actForItself(char** const arguments) {
  const auto responsible = reinterpret_cast<Responsible>(
      dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid"));
  if (responsible != nullptr && responsible(getpid()) != getpid()) {
    start(arguments, POSIX_SPAWN_SETEXEC); // Only returns if it fails.
  }
}

bool wouldSeeScreen() {
  std::string name{"kaplet"};
  std::string argument{kMaySeeScreen};
  std::array<char*, 3> arguments{name.data(), argument.data(), nullptr};
  const auto started = start(arguments.data(), 0);
  int status{};
  return started && waitpid(*started, &status, 0) == *started && WIFEXITED(status) &&
         WEXITSTATUS(status) == 0;
}

void rememberItself() {} // Its place stays the same.

void startAgain() {
  std::string name{"kaplet"};
  std::array<char*, 2> arguments{name.data(), nullptr};
  start(arguments.data(), POSIX_SPAWN_SETEXEC);
}

} // namespace kaplet
