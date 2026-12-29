#include "itself.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#include <windows.h>

#include <process.h>
#else
#include <unistd.h>
#endif

namespace kaplet {
namespace {

std::filesystem::path itself;

} // namespace

void actForItself(char**) {}
bool wouldSeeScreen() {
  return false;
}

void rememberItself() {
#ifdef _WIN32
  std::array<wchar_t, 32'768> path{};
  GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  itself = path.data();
#else
  std::error_code ignored;
  itself = std::filesystem::read_symlink("/proc/self/exe", ignored);
#endif
}

void startAgain() {
#ifdef _WIN32
  // Windows cannot replace a process, so this one stays until the next one ends. Otherwise the
  // terminal would take its input back.
  const auto name = L"\"" + itself.wstring() + L"\"";
  if (const auto result = _wspawnl(_P_WAIT, itself.c_str(), name.c_str(), nullptr); result != -1) {
    std::_Exit(static_cast<int>(result));
  }
#else
  std::array<char, 7> name{"kaplet"};
  std::array<char*, 2> arguments{name.data(), nullptr};
  execv(itself.c_str(), arguments.data());
#endif
}

} // namespace kaplet
