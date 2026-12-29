#include "moving.hpp"

#include "records.hpp"

#include <stored.hpp>

#include <string>
#include <system_error>

namespace app {

namespace fs = std::filesystem;

std::map<net::Key, Moving> loadMoving(const fs::path& folder) {
  std::map<net::Key, Moving> result;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator{folder, error}) {
    const auto key = keyOf(entry.path().filename().string());
    const auto records = key ? readRecords(entry.path()) : std::nullopt;
    if (!records) {
      continue;
    }
    for (const auto& record : *records) {
      if (const auto file = kapb::decode<stored::Moving>(record)) {
        const std::u8string path{file->path.begin(), file->path.end()};
        result[*key].push_back({.id = file->id,
                                .sending = file->sending,
                                .accepted = file->accepted,
                                .checks = file->checks,
                                .name = std::string{file->name},
                                .size = file->size,
                                .path = path,
                                .changedAt = file->changed_at});
      }
    }
  }
  return result;
}

bool saveMoving(const net::Key& key, const Moving& files, const fs::path& folder) {
  const auto place = folder / toFileName(key);
  std::error_code error;
  if (files.empty()) {
    for (const auto* const ending : {"", ".old"}) {
      auto path = place;
      fs::remove(path += ending, error);
    }
    return !error;
  }
  Records records;
  for (const auto& file : files) {
    const auto path = file.path.u8string();
    addRecord(records, stored::Moving{.id = file.id,
                                      .sending = file.sending,
                                      .accepted = file.accepted,
                                      .checks = file.checks,
                                      .name = file.name,
                                      .size = file.size,
                                      .path = std::string{path.begin(), path.end()},
                                      .changed_at = file.changedAt});
  }
  return writeRecords(place, records);
}

} // namespace app
