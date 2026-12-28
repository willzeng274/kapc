#include "here.hpp"

#include <net/outside_wire.hpp>

#include <array>
#include <cstdlib>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace app {
namespace {

namespace fs = std::filesystem;

fs::path fromEnvironment(const char* const name) {
  const char* const value = std::getenv(name);
  return value == nullptr ? fs::path{} : fs::path{value};
}

} // namespace

fs::path folder() {
#if defined(_WIN32)
  return fromEnvironment("APPDATA") / "kapc";
#elif defined(__APPLE__)
  return fromEnvironment("HOME") / "Library" / "Application Support" / "kapc";
#else
  const auto data = fromEnvironment("XDG_DATA_HOME");
  return (data.is_absolute() ? data : fromEnvironment("HOME") / ".local" / "share") / "kapc";
#endif
}

std::string relay(const std::string& ofSettings) {
  if (!ofSettings.empty()) {
    return ofSettings;
  }
  const char* const other = std::getenv("KAPC_RELAY");
  return other == nullptr ? "https://relay.awz.run/" : other;
}

std::vector<std::string> stunServers() {
  const char* const others = std::getenv("KAPC_STUN");
  if (others == nullptr) {
    return net::OutsideWire::usualServers();
  }
  std::vector<std::string> result;
  std::istringstream words{others};
  for (std::string word; words >> word;) {
    result.push_back(word);
  }
  return result;
}

std::string computerName() {
  std::array<char, 256> name{};
#ifdef _WIN32
  auto size = static_cast<DWORD>(name.size());
  GetComputerNameA(name.data(), &size);
#else
  gethostname(name.data(), name.size() - 1);
#endif
  const std::string full{name.data()};
  const auto first = full.substr(0, full.find('.'));
  return first.empty() ? "Computer" : first;
}

} // namespace app
