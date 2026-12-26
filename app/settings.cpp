#include "settings.hpp"

#include "records.hpp"

#include <stored.hpp>

#include <algorithm>
#include <cstring>
#include <optional>
#include <string_view>
#include <system_error>

namespace app {
namespace {

namespace fs = std::filesystem;

template <typename To> To copy(const auto& from) {
  To to{};
  static_assert(sizeof(to) == sizeof(from));
  std::memcpy(to.data(), from.data(), sizeof(to));
  return to;
}
using WireKey = decltype(stored::Known::key);

std::vector<std::string> split(std::string_view lines) {
  std::vector<std::string> result;
  while (!lines.empty()) {
    const auto end = std::min(lines.find('\n'), lines.size());
    result.emplace_back(lines.substr(0, end));
    lines.remove_prefix(std::min(end + 1, lines.size()));
  }
  return result;
}

} // namespace

Known* Settings::find(const net::Key& key) {
  const auto found = std::ranges::find(known, key, &Known::key);
  return found == known.end() ? nullptr : &*found;
}

Loaded load(const fs::path& file) {
  const auto records = readRecords(file);
  const auto general = records && !records->empty()
                           ? kapb::decode<stored::Settings>(records->front())
                           : std::nullopt;
  if (!general) {
    std::error_code error;
    const bool isDamaged = fs::exists(file, error);
    if (isDamaged) {
      auto aside = file;
      fs::rename(file, aside += ".damaged", error);
    }
    return {.settings = {.secret = net::makeKeyPair().secret, .known = {}}, .isDamaged = isDamaged};
  }
  Settings settings;
  settings.secret = copy<net::Key>(general->secret);
  settings.name = general->name;
  settings.clipboard = general->clipboard;
  settings.sound = general->sound;
  settings.virtualScreen = general->virtual_screen;
  settings.mostMbps = static_cast<int>(general->most_mbps);
  for (const auto& record : *records) {
    if (const auto known = kapb::decode<stored::Known>(record)) {
      settings.known.push_back({.key = copy<net::Key>(known->key),
                                .name = std::string{known->name},
                                .withoutAsking = known->without_asking,
                                .addresses = split(known->addresses)});
    }
  }
  return {.settings = std::move(settings)};
}

bool save(const Settings& settings, const fs::path& file) {
  Records records;
  addRecord(records, stored::Settings{.secret = copy<WireKey>(settings.secret),
                                      .name = settings.name,
                                      .clipboard = settings.clipboard,
                                      .sound = settings.sound,
                                      .virtual_screen = settings.virtualScreen,
                                      .most_mbps = static_cast<std::uint32_t>(settings.mostMbps)});
  for (const auto& known : settings.known) {
    std::string addresses;
    for (const auto& address : known.addresses) {
      addresses += address + "\n";
    }
    addRecord(records, stored::Known{.key = copy<WireKey>(known.key),
                                     .name = known.name,
                                     .without_asking = known.withoutAsking,
                                     .addresses = addresses});
  }
  return writeRecords(file, records);
}

} // namespace app
