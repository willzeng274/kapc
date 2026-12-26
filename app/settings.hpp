#pragma once

#include <net/crypto.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace app {

// Another computer that this one trusts.
struct Known {
  net::Key key{};
  std::string name{};
  bool withoutAsking{};
  std::vector<std::string> addresses{}; // The newest first.
  bool operator==(const Known&) const = default;
};

struct Settings {
  net::Key secret{};
  std::string name{}; // Of this computer, for others.
  bool clipboard{true};
  bool sound{true};
  bool virtualScreen{true};
  int mostMbps{}; // 0 for as fast as the network allows.
  std::vector<Known> known{};
  bool operator==(const Settings&) const = default;

  [[nodiscard]] Known* find(const net::Key& key);
};

// New ones, with a new secret, if there is no such file. Throws if there is one
// that cannot be read, because losing it means pairing everything again.
[[nodiscard]] Settings load(const std::filesystem::path& file);
// Either all of it is written, or nothing changes. False if it did not work.
bool save(const Settings& settings, const std::filesystem::path& file);

} // namespace app
