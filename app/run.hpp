#pragma once

#include <filesystem>
#include <string>

namespace app {

// One run of a program, from start to end. Its journal then says why the one before ended.
class Run {
public:
  // Opens the journal in that folder.
  Run(std::filesystem::path folder, const std::string& program, const std::string& version);
  ~Run();
  Run(const Run&) = delete;
  Run& operator=(const Run&) = delete;

private:
  std::filesystem::path folder_;
};

// Everything that helps to find out what went wrong, in one text: the version, the system, the
// journals, and where it crashed. Nothing in it is what someone wrote, copied, saw or ran.
[[nodiscard]] std::string report(const std::filesystem::path& folder, const std::string& version);

} // namespace app
