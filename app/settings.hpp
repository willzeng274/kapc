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

struct Loaded {
  Settings settings{};
  // They could not be read, so these are new, and everything has to be paired again.
  bool isDamaged{};
};
// New ones, with a new secret, if there is no file that can be read.
[[nodiscard]] Loaded load(const std::filesystem::path& file);
// False if it did not work. Then nothing changed.
bool save(const Settings& settings, const std::filesystem::path& file);

} // namespace app
