#include "talks.hpp"

#include "records.hpp"

#include <stored.hpp>

#include <algorithm>
#include <system_error>

namespace app {
namespace {

namespace fs = std::filesystem;

// Nobody reads further back, and the whole file is written for each message.
constexpr std::size_t kMostStored = 1000;

} // namespace

Node::Talks loadTalks(const fs::path& folder) {
  Node::Talks talks;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator{folder, error}) {
    const auto key = keyOf(entry.path().filename().string());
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
  const auto file = folder / toFileName(key);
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
