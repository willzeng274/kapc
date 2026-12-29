#pragma once

#include <net/crypto.hpp>

#include <kapb/message.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace app {

// Files with some messages one after another. A crash or a power cut while one is
// written leaves the one before.
using Records = std::vector<net::Bytes>;

// False if it did not work. Then nothing changed.
bool writeRecords(const std::filesystem::path& file, const Records& records);
// If the file is damaged or gone, the one before it. Nothing if there is none.
[[nodiscard]] std::optional<Records> readRecords(const std::filesystem::path& file);

void addRecord(Records& records, const auto& message) {
  net::Bytes bytes;
  if (kapb::encode(message, bytes)) { // Always, unless a text is longer than any we make.
    records.push_back(std::move(bytes));
  }
}

// For a file about one computer.
[[nodiscard]] std::string toFileName(const net::Key& key);
[[nodiscard]] std::optional<net::Key> keyOf(const std::string& fileName);

} // namespace app
