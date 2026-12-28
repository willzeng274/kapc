// Runs one command for kapc or kaplet, as an app of its own. So macOS asks whether commands
// may read the Desktop and other folders, and a yes to that or to anything else that kapc
// may do never counts for the other.

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>

extern char** environ;

int main(int, char** const arguments) {
  if (arguments[1] == nullptr) {
    return EXIT_FAILURE;
  }
  // It gets what the whole group is told, and should outlive the command.
  constexpr std::array kIgnored{SIGTERM, SIGINT, SIGHUP};
  sigset_t usual;
  sigemptyset(&usual);
  for (const int each : kIgnored) {
    signal(each, SIG_IGN);
    sigaddset(&usual, each);
  }
  posix_spawnattr_t how{};
  posix_spawnattr_init(&how);
  posix_spawnattr_setsigdefault(&how, &usual);
  posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGDEF);
  pid_t child{};
  if (posix_spawn(&child, arguments[1], nullptr, &how, arguments + 1, environ) != 0) {
    constexpr int kCannotStart = 127; // As shells do.
    return kCannotStart;
  }
  int status{};
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
  }
  constexpr int kSignals = 128; // As shells do.
  return WIFSIGNALED(status) ? kSignals + WTERMSIG(status) : WEXITSTATUS(status);
}
