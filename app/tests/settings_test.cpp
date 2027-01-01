#include "settings.hpp"
#include "talks.hpp"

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
                    .virtualScreen = true,
                    .background = false,
                    .detailedJournal = false,
                    .relay = "https://relay.example.com/",
                    .fromAnywhere = false,
                    .stream = {app::Quality::balanced, 30, 5},
                    .prefer = session::Prefer::sharp,
                    .known = {}};
  settings.shortcuts[2] = {.key = 0x70004, .modifiers = 3};
  settings.known.push_back(
      {.key = net::makeKeyPair().open,
       .name = "Laptop",
       .kind = app::Kind::phone,
       .withoutAsking = true,
       .wantsUsAwake = true,
       .addresses = {"laptop.local", "192.0.2.7"},
       .meetsAs = "[fd6b:6170::1]:1",
       .quality = app::Quality::saver,
       .perSecond = 120,
       .route = app::Route::tailnet,
       .may = {.mouse = false, .keys = false},
       .lastSeen = std::chrono::system_clock::time_point{std::chrono::seconds{1'798'000'000}}});
  settings.known.push_back({.key = net::makeKeyPair().open, .name = "Desk", .addresses = {}});
  settings.known.push_back(
      {.key = net::makeKeyPair().open, .name = "Tablet", .may = {.keys = false}});
  return settings;
}

} // namespace

TEST_CASE("settings are the same after starting again") {
  const Folder folder;
  const auto file = folder.path / "deep" / "settings";
  const auto settings = example();
  REQUIRE(app::save(settings, file));
  CHECK(app::load(file).settings == settings);
  auto changed = settings;
  changed.known.pop_back();
  REQUIRE(app::save(changed, file));
  CHECK(app::load(file).settings == changed);
#ifndef _WIN32
  CHECK(fs::status(file).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
#endif
}

TEST_CASE("each computer starts with its own secret") {
  const Folder folder;
  const auto one = app::load(folder.path / "none");
  CHECK(one.settings.secret != app::load(folder.path / "none").settings.secret);
  CHECK(one.settings.known.empty());
  CHECK(!one.isDamaged);
}

TEST_CASE("a damaged file gives the settings before it") {
  const Folder folder;
  const auto file = folder.path / "settings";
  const auto before = example();
  auto after = before;
  after.known.pop_back();
  REQUIRE(app::save(before, file));
  REQUIRE(app::save(after, file));
  // By any single changed byte, or a missing end.
  const auto size = fs::file_size(file);
  SUBCASE("changed") {
    for (std::uintmax_t at = 0; at < size; ++at) {
      REQUIRE(app::save(after, file));
      std::fstream damaged{file, std::ios::binary | std::ios::in | std::ios::out};
      damaged.seekg(static_cast<std::streamoff>(at));
      const auto byte = static_cast<char>(damaged.get());
      damaged.seekp(static_cast<std::streamoff>(at));
      damaged.put(static_cast<char>(byte ^ 1));
      damaged.close();
      const auto loaded = app::load(file);
      REQUIRE((loaded.settings == before || loaded.settings == after));
      REQUIRE(!loaded.isDamaged);
      REQUIRE(app::save(before, file));
    }
  }
  SUBCASE("cut off") {
    fs::resize_file(file, size / 2);
    CHECK(app::load(file).settings == before);
    // And it does not get lost with the next one that is saved.
    REQUIRE(app::save(after, file));
    fs::resize_file(file, 0);
    CHECK(app::load(file).settings == before);
  }
}

TEST_CASE("when nothing can be read it starts again, and keeps the damaged file") {
  const Folder folder;
  const auto file = folder.path / "settings";
  REQUIRE(app::save(example(), file));
  fs::resize_file(file, 20);
  const auto loaded = app::load(file);
  CHECK(loaded.isDamaged);
  CHECK(loaded.settings.known.empty());
  CHECK(loaded.settings.secret != net::Key{});
  CHECK(fs::file_size(folder.path / "settings.damaged") == 20);
}

TEST_CASE("what was said is there after starting again") {
  const Folder folder;
  const auto one = net::makeKeyPair().open;
  const auto two = net::makeKeyPair().open;
  const session::Talk talk{
      .said = {{.id = 3, .byUs = true, .arrived = false, .text = "Grüße"},
               {.id = 5, .byUs = false, .arrived = true, .text = std::string(100'000, 'x')}},
      .lastOurs = 9,
      .lastTheirs = 5};
  REQUIRE(app::saveTalk(one, talk, folder.path));
  REQUIRE(app::saveTalk(two, {.said = {}, .lastOurs = 1}, folder.path));
  CHECK(app::loadTalks(folder.path) ==
        app::Node::Talks{{one, talk}, {two, {.said = {}, .lastOurs = 1}}});
  REQUIRE(app::saveTalk(one, {}, folder.path));
  CHECK(app::loadTalks(folder.path).size() == 1);
  CHECK(app::loadTalks(folder.path / "none").empty());
}

TEST_CASE("a computer can have its own quality") {
  const auto settings = example();
  CHECK(settings.streamOf(settings.known[0].key) == app::Stream{app::Quality::saver, 120, 5});
  CHECK(settings.streamOf(settings.known[1].key) == settings.stream);
}

TEST_CASE("a trusted computer can be found by its key") {
  auto settings = example();
  auto* const known = settings.find(settings.known[1].key);
  REQUIRE(known != nullptr);
  CHECK(known->name == "Desk");
  CHECK(settings.find({}) == nullptr);
}
