#include "crash.hpp"

#include <array>
#include <csignal>
#include <string>

#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>

namespace app {
namespace {

std::string path; // Nothing may be allocated any more once it is needed.

void onCrash(const int signal) {
  std::array<void*, 64> frames{};
  if (const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600); file >= 0) {
    backtrace_symbols_fd(frames.data(), backtrace(frames.data(), frames.size()), file);
    close(file);
  }
  std::signal(signal, SIG_DFL);
  std::raise(signal);
}

} // namespace

void noteCrashesIn(const std::filesystem::path& file) {
  path = file.string();
  std::array<void*, 1> first{};
  static_cast<void>(backtrace(first.data(), first.size())); // Loads what it needs.
  for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) {
    std::signal(signal, onCrash);
  }
}

std::vector<std::filesystem::path> crashesOfSystem() {
  return {};
}

} // namespace app
