#pragma once

#include "shortcuts.hpp"

#include <net/crypto.hpp>
#include <session/session.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace app {

enum class Quality : std::uint8_t { saver = 1, balanced, high, maximum };

// How to show the screen of another computer.
struct Stream {
  Quality quality{Quality::maximum};
  int perSecond{60};
  int leastPerSecond{15};
  bool operator==(const Stream&) const = default;
};

// What screens can show.
inline constexpr std::array kPerSecond{30, 60, 120};
// With fewer it is no longer clear where things went.
inline constexpr int kFewestPerSecond = 5;
inline constexpr int kMostLeastPerSecond = 60; // What every screen can show.

// How to reach another computer. Either prefers the local network.
enum class Route : std::uint8_t { either = 1, local, tailnet };

// Another computer that this one trusts.
// What another one is, as it said when it was connected.
enum class Kind : std::uint8_t {
  computer,
  phone,  // That a computer shares.
  agent,  // A program. This and the next only use others, and have no screen of their own.
  remote, // The app on a phone.
};

struct Known {
  net::Key key{};
  std::string name{};
  Kind kind{};
  bool withoutAsking{};
  bool isGuest{}; // Came with an invitation from here, so it may only find this one at the relay.
  bool wantsUsAwake{};                  // So that it can reach this one.
  std::vector<std::string> addresses{}; // The newest first.
  std::string meetsAs{};                // Its address at the relay, if it waits there.
  // As in the settings if empty.
  std::optional<Quality> quality{};
  std::optional<int> perSecond{};
  std::optional<int> leastPerSecond{};
  Route route{Route::either};
  session::May may{};
  std::vector<std::uint16_t> ports{}; // Here, that may lead there.
  std::chrono::system_clock::time_point lastSeen{};
  net::Key sharedBy{};                           // Who brought it. Zeros if it was paired here.
  std::chrono::system_clock::time_point until{}; // Forgotten then. Zero for never.
  bool operator==(const Known&) const = default;
};

struct Settings {
  net::Key secret{};
  std::string name{}; // Of this computer, for others.
  bool clipboard{true};
  bool sound{true};
  bool virtualScreen{};
  bool phones{};         // Others can use those that are connected to this computer.
  bool background{true}; // Others can reach this computer while the window is closed.
  bool detailedJournal{true};
  std::string relay{};     // Its address, or empty for the usual one.
  bool fromAnywhere{true}; // Paired computers find this one at the relay when nothing else works.
  Stream stream{};
  session::Prefer prefer{session::Prefer::either};
  Shortcuts shortcuts{defaultShortcuts()};
  std::vector<Known> known{};
  bool operator==(const Settings&) const = default;

  [[nodiscard]] Known* find(const net::Key& key);
  [[nodiscard]] const Known* find(const net::Key& key) const;
  // With what is set for this computer.
  [[nodiscard]] Stream streamOf(const net::Key& key) const;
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
