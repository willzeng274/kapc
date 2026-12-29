#pragma once

#include <filesystem>
#include <vector>

namespace app {

// From now on, a crash of this program leaves a file that says where it was. tools/where.py finds
// the lines for it. macOS writes better ones by itself.
void noteCrashesIn(const std::filesystem::path& file);

// What the system wrote about crashes of kapc lately.
[[nodiscard]] std::vector<std::filesystem::path> crashesOfSystem();

} // namespace app
