#pragma once

#include <net/crypto.hpp>
#include <session/file_share.hpp>

#include <filesystem>
#include <map>
#include <vector>

namespace app {

// The files that were on their way, so that they go on after a restart.
using Moving = std::vector<session::UnfinishedFile>;
[[nodiscard]] std::map<net::Key, Moving> loadMoving(const std::filesystem::path& folder);
// None deletes the file. False if it did not work.
bool saveMoving(const net::Key& key, const Moving& files, const std::filesystem::path& folder);

} // namespace app
