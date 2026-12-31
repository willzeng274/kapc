#include "crash.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <system_error>

namespace app {

void noteCrashesIn(const std::filesystem::path&) {}

std::vector<std::filesystem::path> crashesOfSystem() {
  namespace fs = std::filesystem;
  constexpr std::size_t kMost = 3;        // More are mostly the same crash again.
  constexpr std::chrono::days kLately{7}; // Older ones are mostly of an older version.
  std::vector<fs::path> found;
  const auto* const home = std::getenv("HOME");
  std::error_code error;
  for (const auto& file : fs::directory_iterator{
           fs::path{home == nullptr ? "" : home} / "Library/Logs/DiagnosticReports", error}) {
    const auto name = file.path().filename().string();
    if (name.starts_with("kapc-") && name.ends_with(".ips") &&
        fs::file_time_type::clock::now() - file.last_write_time(error) < kLately) {
      found.push_back(file.path());
    }
  }
  std::ranges::sort(found, std::greater{}); // Their names have the time.
  found.resize(std::min(found.size(), kMost));
  return found;
}

} // namespace app
