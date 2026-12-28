#include "started.hpp"

#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace app {
namespace {

// Nobody repeats a command from so long ago.
constexpr std::size_t kMost = 10'000;

std::string toText(const session::CommandId& id) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text;
  for (const unsigned each : id) {
    text += kDigits[each >> 4];
    text += kDigits[each & 0xF];
  }
  return text;
}

} // namespace

Started::Started(std::filesystem::path file) : file_{std::move(file)} {
  std::vector<std::string> lines;
  std::ifstream in{file_};
  for (std::string line; std::getline(in, line);) {
    lines.push_back(line);
  }
  if (lines.size() > kMost) {
    lines.erase(lines.begin(), lines.end() - kMost / 2);
    std::ofstream out{file_, std::ios::trunc};
    for (const auto& line : lines) {
      out << line << '\n';
    }
  }
  known_ = {lines.begin(), lines.end()};
}

bool Started::isFirstTime(const session::CommandId& id) {
  const auto text = toText(id);
  if (!known_.insert(text).second) {
    return false;
  }
  std::error_code ignored;
  std::filesystem::create_directories(file_.parent_path(), ignored);
  std::ofstream out{file_, std::ios::app};
  out << text << '\n';
  out.flush();
  return out.good();
}

} // namespace app
