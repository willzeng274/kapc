#include "settings.hpp"

#include "records.hpp"

#include <stored.hpp>

#include <algorithm>
#include <cstring>
#include <optional>
#include <sstream>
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

std::optional<Quality> toQuality(const std::uint8_t stored) {
  return stored < static_cast<int>(Quality::saver) || stored > static_cast<int>(Quality::maximum)
             ? std::nullopt
             : std::optional{static_cast<Quality>(stored)};
}

// One from a newer version counts as a computer.
Kind toKind(const std::uint8_t number) {
  return number <= static_cast<std::uint8_t>(Kind::remote) ? static_cast<Kind>(number)
                                                           : Kind::computer;
}

Route toRoute(const std::optional<std::uint8_t> stored) {
  return stored == static_cast<int>(Route::local)     ? Route::local
         : stored == static_cast<int>(Route::tailnet) ? Route::tailnet
                                                      : Route::either;
}

std::optional<int> orNothing(const std::uint8_t stored) {
  return stored == 0 ? std::nullopt : std::optional<int>{stored};
}

std::vector<std::string> split(std::string_view lines) {
  std::vector<std::string> result;
  while (!lines.empty()) {
    const auto end = std::min(lines.find('\n'), lines.size());
    result.emplace_back(lines.substr(0, end));
    lines.remove_prefix(std::min(end + 1, lines.size()));
  }
  return result;
}

std::chrono::system_clock::time_point toTime(const std::uint64_t seconds) {
  return std::chrono::system_clock::time_point{std::chrono::seconds{seconds}};
}
std::vector<std::uint16_t> toPorts(const std::string_view text) {
  std::vector<std::uint16_t> ports;
  std::istringstream words{std::string{text}};
  for (std::uint16_t port{}; words >> port;) {
    ports.push_back(port);
  }
  return ports;
}
std::uint64_t toSeconds(const std::chrono::system_clock::time_point time) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count());
}

} // namespace

const Known* Settings::find(const net::Key& key) const {
  const auto found = std::ranges::find(known, key, &Known::key);
  return found == known.end() ? nullptr : &*found;
}

Stream Settings::streamOf(const net::Key& key) const {
  const auto* const other = find(key);
  if (other == nullptr) {
    return stream;
  }
  return {.quality = other->quality.value_or(stream.quality),
          .perSecond = other->perSecond.value_or(stream.perSecond),
          .leastPerSecond = other->leastPerSecond.value_or(stream.leastPerSecond)};
}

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
  settings.background = general->background;
  settings.detailedJournal = !general->short_journal.value_or(false);
  settings.relay = general->relay.value_or("");
  settings.phones = general->phones.value_or(false);
  settings.fromAnywhere = !general->only_nearby.value_or(false);
  settings.stream = {.quality = toQuality(general->quality).value_or(Quality::maximum),
                     .perSecond = general->per_second,
                     .leastPerSecond = general->least_per_second};
  settings.prefer = static_cast<session::Prefer>(general->prefer);
  for (const auto& record : *records) {
    if (const auto shortcut = kapb::decode<stored::Shortcut>(record);
        shortcut && shortcut->action < kActions) {
      settings.shortcuts[shortcut->action] = {.key = shortcut->key,
                                              .modifiers = shortcut->modifiers};
    }
    if (const auto known = kapb::decode<stored::Known>(record)) {
      settings.known.push_back(
          {.key = copy<net::Key>(known->key),
           .name = std::string{known->name},
           .kind = toKind(known->kind.value_or(0)),
           .withoutAsking = known->without_asking,
           .isGuest = known->is_guest.value_or(false),
           .wantsUsAwake = known->wants_us_awake,
           .addresses = split(known->addresses),
           .meetsAs = std::string{known->meets_as.value_or("")},
           .quality = toQuality(known->quality),
           .perSecond = orNothing(known->per_second),
           .leastPerSecond = orNothing(known->least_per_second),
           .route = toRoute(known->route),
           .may = {.screen = !known->keeps_screen.value_or(false),
                   .mouse = !known->keeps_mouse.value_or(known->keeps_input.value_or(false)),
                   .keys = !known->keeps_keys.value_or(known->keeps_input.value_or(false)),
                   .clipboard = !known->keeps_clipboard.value_or(false),
                   .share = known->may_share.value_or(false),
                   .shell = known->may_shell.value_or(false)},
           .ports = toPorts(known->ports.value_or("")),
           .lastSeen = toTime(known->last_seen.value_or(0)),
           .sharedBy = known->shared_by ? copy<net::Key>(*known->shared_by) : net::Key{},
           .until = toTime(known->until.value_or(0))});
    }
  }
  return {.settings = std::move(settings)};
}

bool save(const Settings& settings, const fs::path& file) {
  Records records;
  addRecord(records,
            stored::Settings{.secret = copy<WireKey>(settings.secret),
                             .name = settings.name,
                             .clipboard = settings.clipboard,
                             .sound = settings.sound,
                             .virtual_screen = settings.virtualScreen,
                             .background = settings.background,
                             .quality = static_cast<std::uint8_t>(settings.stream.quality),
                             .per_second = static_cast<std::uint8_t>(settings.stream.perSecond),
                             .least_per_second =
                                 static_cast<std::uint8_t>(settings.stream.leastPerSecond),
                             .prefer = static_cast<std::uint8_t>(settings.prefer),
                             .short_journal = !settings.detailedJournal,
                             .relay = settings.relay,
                             .only_nearby = !settings.fromAnywhere,
                             .phones = settings.phones});
  for (std::size_t action = 0; action < kActions; ++action) {
    if (const auto& shortcut = settings.shortcuts[action]; shortcut != defaultShortcuts()[action]) {
      addRecord(records, stored::Shortcut{.action = static_cast<std::uint8_t>(action),
                                          .key = shortcut.key,
                                          .modifiers = shortcut.modifiers});
    }
  }
  for (const auto& known : settings.known) {
    std::string addresses;
    for (const auto& address : known.addresses) {
      addresses += address + "\n";
    }
    std::string ports;
    for (const auto port : known.ports) {
      ports += std::to_string(port) + " ";
    }
    addRecord(records,
              stored::Known{.key = copy<WireKey>(known.key),
                            .name = known.name,
                            .without_asking = known.withoutAsking,
                            .wants_us_awake = known.wantsUsAwake,
                            .addresses = addresses,
                            .quality = static_cast<std::uint8_t>(
                                known.quality ? static_cast<int>(*known.quality) : 0),
                            .per_second = static_cast<std::uint8_t>(known.perSecond.value_or(0)),
                            .least_per_second =
                                static_cast<std::uint8_t>(known.leastPerSecond.value_or(0)),
                            .route = static_cast<std::uint8_t>(known.route),
                            .keeps_screen = !known.may.screen,
                            .keeps_input = !known.may.allInput(),
                            .keeps_clipboard = !known.may.clipboard,
                            .last_seen = toSeconds(known.lastSeen),
                            .may_share = known.may.share,
                            .shared_by = copy<WireKey>(known.sharedBy),
                            .until = toSeconds(known.until),
                            .may_shell = known.may.shell,
                            .ports = ports,
                            .is_guest = known.isGuest,
                            .keeps_mouse = !known.may.mouse,
                            .keeps_keys = !known.may.keys,
                            .meets_as = known.meetsAs,
                            .kind = static_cast<std::uint8_t>(known.kind)});
  }
  return writeRecords(file, records);
}

} // namespace app
