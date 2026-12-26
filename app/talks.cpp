#include "talks.hpp"

#include "records.hpp"

#include <stored.hpp>

#include <algorithm>
#include <charconv>
#include <string>
#include <system_error>

namespace app {
namespace {

namespace fs = std::filesystem;

// Nobody reads further back, and the whole file is written for each message.
constexpr std::size_t kMostStored = 1000;

std::string toName(const net::Key& key) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string name;
  for (const auto byte : key) {
    name += kDigits[std::to_integer<std::size_t>(byte >> 4)];
    name += kDigits[std::to_integer<std::size_t>(byte & std::byte{0xF})];
  }
  return name;
}

std::optional<net::Key> toKey(const std::string& name) {
  net::Key key;
  if (name.size() != 2 * key.size()) {
    return std::nullopt;
  }
  for (std::size_t at = 0; at < key.size(); ++at) {
    const char* const digits = name.data() + 2 * at;
    std::uint8_t byte = 0;
    if (std::from_chars(digits, digits + 2, byte, 16).ptr != digits + 2) {
      return std::nullopt;
    }
    key[at] = std::byte{byte};
  }
  return key;
}

} // namespace

Node::Talks loadTalks(const fs::path& folder) {
  Node::Talks talks;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator{folder, error}) {
    const auto key = toKey(entry.path().filename().string());
    const auto records = key ? readRecords(entry.path()) : std::nullopt;
    if (!records) {
      continue;
    }
    auto& talk = talks[*key];
    for (const auto& record : *records) {
      if (const auto start = kapb::decode<stored::Talk>(record)) {
        talk.lastOurs = start->last_ours;
        talk.lastTheirs = start->last_theirs;
      } else if (const auto said = kapb::decode<stored::Said>(record)) {
        talk.said.push_back({.id = said->id,
                             .byUs = said->by_us,
                             .arrived = said->arrived,
                             .text = std::string{said->text}});
      }
    }
  }
  return talks;
}

bool saveTalk(const net::Key& key, const session::Talk& talk, const fs::path& folder) {
  const auto file = folder / toName(key);
  if (talk == session::Talk{}) {
    std::error_code error;
    for (const auto* const ending : {"", ".old"}) {
      auto path = file;
      fs::remove(path += ending, error);
    }
    return !error;
  }
  Records records;
  addRecord(records, stored::Talk{.last_ours = talk.lastOurs, .last_theirs = talk.lastTheirs});
  const auto skipped = talk.said.size() - std::min(talk.said.size(), kMostStored);
  for (auto at = skipped; at < talk.said.size(); ++at) {
    const auto& said = talk.said[at];
    addRecord(records,
              stored::Said{
                  .id = said.id, .by_us = said.byUs, .arrived = said.arrived, .text = said.text});
  }
  return writeRecords(file, records);
}

} // namespace app
