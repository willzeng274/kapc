#pragma once

#include <session/commands.hpp>

#include <filesystem>
#include <set>

namespace app {

// The commands that others ever started here, so that none runs twice, also after a crash.
class Started {
public:
  explicit Started(std::filesystem::path file);
  // Stores it before it returns. False if it was there already, or cannot be stored.
  [[nodiscard]] bool isFirstTime(const session::CommandId& id);

private:
  const std::filesystem::path file_;
  std::set<std::string> known_;
};

} // namespace app
