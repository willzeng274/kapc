#include "settings.hpp"

#include <kapb/bytes.hpp>
#include <stored.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <system_error>

namespace app {
namespace {

namespace fs = std::filesystem;
using Length = std::uint32_t; // In front of each message.

template <typename To> To copy(const auto& from) {
  To to{};
  static_assert(sizeof(to) == sizeof(from));
  std::memcpy(to.data(), from.data(), sizeof(to));
  return to;
}
using WireKey = decltype(stored::Known::key);

void add(net::Bytes& all, const auto& message) {
  net::Bytes bytes;
  if (!kapb::encode(message, bytes)) {
    return; // Only if a name is longer than any that we make.
  }
  const auto at = all.size();
  all.resize(at + sizeof(Length));
  kapb::store(all.data() + at, static_cast<Length>(bytes.size()));
  all.insert(all.end(), bytes.begin(), bytes.end());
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

// Nothing at the end, or if it is damaged.
std::optional<net::ByteView> next(net::ByteView& rest) {
  if (rest.size() < sizeof(Length)) {
    return std::nullopt;
  }
  const std::size_t size = kapb::load<Length>(rest.data());
  rest = rest.subspan(sizeof(Length));
  if (size > rest.size()) {
    return std::nullopt;
  }
  const auto message = rest.first(size);
  rest = rest.subspan(size);
  return message;
}

} // namespace

Known* Settings::find(const net::Key& key) {
  const auto found = std::ranges::find(known, key, &Known::key);
  return found == known.end() ? nullptr : &*found;
}

Settings load(const fs::path& file) {
  Settings settings;
  std::error_code error;
  if (!fs::exists(file, error) && !error) {
    settings.secret = net::makeKeyPair().secret;
    return settings;
  }
  std::ifstream in{file, std::ios::binary};
  const std::vector<char> content{std::istreambuf_iterator<char>{in}, {}};
  net::ByteView rest = std::as_bytes(std::span{content});
  const auto first = next(rest);
  const auto general = first ? kapb::decode<stored::Settings>(*first) : std::nullopt;
  if (!general) {
    throw std::runtime_error{"cannot read " + file.string()};
  }
  settings.secret = copy<net::Key>(general->secret);
  settings.name = general->name;
  settings.clipboard = general->clipboard;
  settings.sound = general->sound;
  settings.virtualScreen = general->virtual_screen;
  settings.mostMbps = static_cast<int>(general->most_mbps);
  while (const auto message = next(rest)) {
    if (const auto known = kapb::decode<stored::Known>(*message)) {
      settings.known.push_back({.key = copy<net::Key>(known->key),
                                .name = std::string{known->name},
                                .withoutAsking = known->without_asking,
                                .addresses = split(known->addresses)});
    }
  }
  return settings;
}

bool save(const Settings& settings, const fs::path& file) {
  net::Bytes content;
  add(content, stored::Settings{.secret = copy<WireKey>(settings.secret),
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
    add(content, stored::Known{.key = copy<WireKey>(known.key),
                               .name = known.name,
                               .without_asking = known.withoutAsking,
                               .addresses = addresses});
  }
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  auto temporary = file;
  temporary += ".new";
  std::ofstream out{temporary, std::ios::binary | std::ios::trunc};
  // Nobody else may see the secret.
  fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write, error);
  out.write(reinterpret_cast<const char*>(content.data()),
            static_cast<std::streamsize>(content.size()));
  out.close();
  if (!out || error) {
    return false;
  }
  fs::rename(temporary, file, error);
  return !error;
}

} // namespace app
