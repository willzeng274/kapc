#include "update.hpp"

#include <windows.h>

#include <process.h>

#include <array>
#include <stdexcept>

namespace kaplet {
namespace {

namespace fs = std::filesystem;

fs::path ownFolder() {
  std::array<wchar_t, 32'768> path{};
  GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  return fs::path{path.data()}.parent_path();
}

} // namespace

std::string_view kind() {
  return "windows-x64";
}

void install(const fs::path& file) {
  const auto fresh = file.parent_path() / "new";
  fs::create_directory(fresh);
  // Windows has it since version 1803, and it reads ZIP files too.
  std::array<wchar_t, MAX_PATH> system{};
  GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
  const auto tar = fs::path{system.data()} / "tar.exe";
  const std::wstring from = L"\"" + file.wstring() + L"\"";
  const std::wstring to = L"\"" + fresh.wstring() + L"\"";
  if (_wspawnl(_P_WAIT, tar.c_str(), L"tar.exe", L"-xf", from.c_str(), L"-C", to.c_str(),
               nullptr) != 0) {
    throw std::runtime_error{"the new version could not be unpacked"};
  }
  // The archive has one folder with everything in it.
  const auto bin = fs::directory_iterator{fresh}->path() / "bin";
  const auto place = ownFolder();
  // Files that are used cannot be removed here, but they can get another name.
  const auto old = place / "old";
  std::error_code ignored;
  fs::remove_all(old, ignored);
  fs::create_directories(old);
  for (const auto& each : fs::directory_iterator{bin}) {
    const auto name = each.path().filename();
    if (fs::exists(place / name)) {
      fs::rename(place / name, old / name);
    }
    fs::copy(each.path(), place / name, fs::copy_options::recursive);
  }
}

} // namespace kaplet
