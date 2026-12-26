#pragma once

#include "node.hpp"

#include <filesystem>

namespace app {

// What was said to and by each computer, in one file for each of them.
[[nodiscard]] Node::Talks loadTalks(const std::filesystem::path& folder);
// An empty one deletes the file. False if it did not work.
bool saveTalk(const net::Key& key, const session::Talk& talk, const std::filesystem::path& folder);

} // namespace app
