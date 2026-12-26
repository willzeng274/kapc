#include "settings.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

namespace fs = std::filesystem;
using app::Settings;

namespace {

struct Folder {
  fs::path path{fs::temp_directory_path() /
                ("kapc-settings-" + std::to_string(std::random_device{}()))};
  ~Folder() { fs::remove_all(path); }
};

Settings example() {
  Settings settings{.secret = net::makeKeyPair().secret,
                    .name = "Büro",
                    .clipboard = false,
                    .sound = true,
                    .virtualScreen = false,
                    .mostMbps = 30,
                    .known = {}};
  settings.known.push_back({.key = net::makeKeyPair().open,
                            .name = "Laptop",
                            .withoutAsking = true,
                            .addresses = {"laptop.local", "192.0.2.7"}});
  settings.known.push_back({.key = net::makeKeyPair().open, .name = "Desk", .addresses = {}});
  return settings;
}

} // namespace

TEST_CASE("settings are the same after starting again") {
  const Folder folder;
  const auto file = folder.path / "deep" / "settings";
  const auto settings = example();
  REQUIRE(app::save(settings, file));
  CHECK(app::load(file) == settings);
  auto changed = settings;
  changed.known.pop_back();
  REQUIRE(app::save(changed, file));
  CHECK(app::load(file) == changed);
#ifndef _WIN32
  CHECK(fs::status(file).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
#endif
}

TEST_CASE("each computer starts with its own secret") {
  const Folder folder;
  const auto one = app::load(folder.path / "none");
  CHECK(one.secret != app::load(folder.path / "none").secret);
  CHECK(one.known.empty());
}

TEST_CASE("a damaged file is not replaced by an empty one") {
  const Folder folder;
  const auto file = folder.path / "settings";
  REQUIRE(app::save(example(), file));
  fs::resize_file(file, 20);
  CHECK_THROWS(static_cast<void>(app::load(file)));
}

TEST_CASE("a trusted computer can be found by its key") {
  auto settings = example();
  auto* const known = settings.find(settings.known[1].key);
  REQUIRE(known != nullptr);
  CHECK(known->name == "Desk");
  CHECK(settings.find({}) == nullptr);
}
