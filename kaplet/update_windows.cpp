#include "update.hpp"

#include <windows.h>

#include <process.h>

#include <array>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace kaplet {
namespace {

namespace fs = std::filesystem;

const std::string kOld = "old-";

fs::path ownFolder() {
  std::array<wchar_t, 32'768> path{};
  GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  return fs::path{path.data()}.parent_path();
}

} // namespace

std::string_view kind() {
  return "windows-x64";
}

bool wasReplaced() {
  return false;
}
bool canUpdateAlone() {
  return true;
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
  fs::path bin;
  for (const auto& each : fs::directory_iterator{fresh}) {
    bin = each.path() / "bin";
  }
  if (bin.empty() || !fs::exists(bin / "kaplet.exe")) {
    throw std::runtime_error{"the new version is not whole"};
  }
  const auto place = ownFolder();
  // Files that are used cannot be removed here, but they can get another name. They go with the
  // next version, once nobody uses them any more.
  std::error_code ignored;
  for (const auto& each : fs::directory_iterator{place}) {
    if (each.path().filename().string().starts_with(kOld)) {
      fs::remove_all(each.path(), ignored);
    }
  }
  const auto old = place / (kOld + std::to_string(GetTickCount64()));
  fs::create_directories(old);
  std::vector<fs::path> done;
  try {
    for (const auto& each : fs::directory_iterator{bin}) {
      const auto name = each.path().filename();
      if (fs::exists(place / name)) {
        fs::rename(place / name, old / name);
      }
      done.push_back(name);
      fs::copy(each.path(), place / name, fs::copy_options::recursive);
    }
  } catch (const fs::filesystem_error&) {
    // All of the version before, and not a part of each.
    for (const auto& name : done) {
      fs::remove_all(place / name, ignored);
      fs::rename(old / name, place / name, ignored);
    }
    throw;
  }
}

} // namespace kaplet
