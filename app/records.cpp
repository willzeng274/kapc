#include "records.hpp"

#include <charconv>
#include <kapb/bytes.hpp>
#include <string>
#include <string_view>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <system_error>

#ifdef _WIN32
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace app {
namespace {

namespace fs = std::filesystem;
using Length = std::uint32_t; // In front of each record.

fs::path with(fs::path file, const char* const ending) {
  file += ending;
  return file;
}

// Only then the disk has it, also if the power goes.
bool flush(std::FILE* const file) {
  if (std::fflush(file) != 0) {
    return false;
  }
#if defined(_WIN32)
  return _commit(_fileno(file)) == 0;
#elif defined(__APPLE__)
  return fcntl(fileno(file), F_FULLFSYNC) == 0 || fsync(fileno(file)) == 0;
#else
  return fsync(fileno(file)) == 0;
#endif
}

bool writeWhole(const fs::path& path, const net::ByteView content) {
#ifdef _WIN32
  std::FILE* const file = _wfopen(path.c_str(), L"wb");
#else
  std::FILE* const file = std::fopen(path.c_str(), "wb");
#endif
  if (file == nullptr) {
    return false;
  }
  // Nobody else may see secrets.
  std::error_code error;
  fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, error);
  const bool isWritten =
      std::fwrite(content.data(), 1, content.size(), file) == content.size() && flush(file);
  return std::fclose(file) == 0 && isWritten && !error;
}

std::optional<Records> readOne(const fs::path& path) {
  std::ifstream in{path, std::ios::binary};
  const std::vector<char> content{std::istreambuf_iterator<char>{in}, {}};
  net::ByteView rest = std::as_bytes(std::span{content});
  net::Hash hash;
  if (rest.size() < hash.size()) {
    return std::nullopt;
  }
  std::memcpy(hash.data(), rest.data(), hash.size());
  rest = rest.subspan(hash.size());
  if (net::hash(rest) != hash) {
    return std::nullopt;
  }
  Records records;
  while (rest.size() >= sizeof(Length)) {
    const std::size_t size = kapb::load<Length>(rest.data());
    rest = rest.subspan(sizeof(Length));
    if (size > rest.size()) {
      return std::nullopt;
    }
    records.emplace_back(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
    rest = rest.subspan(size);
  }
  return records;
}

} // namespace

bool writeRecords(const fs::path& file, const Records& records) {
  net::Bytes content;
  for (const auto& record : records) {
    const auto at = content.size();
    content.resize(at + sizeof(Length));
    kapb::store(content.data() + at, static_cast<Length>(record.size()));
    content.insert(content.end(), record.begin(), record.end());
  }
  const auto hash = net::hash(content);
  content.insert(content.begin(), hash.begin(), hash.end());

  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  const auto next = with(file, ".new");
  if (!writeWhole(next, content)) {
    return false;
  }
  if (readOne(file)) { // A damaged one must not replace the good one before it.
    fs::rename(file, with(file, ".old"), error);
  }
  fs::rename(next, file, error);
  return !error;
}

std::optional<Records> readRecords(const fs::path& file) {
  auto records = readOne(file);
  return records ? std::move(records) : readOne(with(file, ".old"));
}

std::string toFileName(const net::Key& key) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string name;
  for (const auto byte : key) {
    name += kDigits[std::to_integer<std::size_t>(byte >> 4)];
    name += kDigits[std::to_integer<std::size_t>(byte & std::byte{0xF})];
  }
  return name;
}

std::optional<net::Key> keyOf(const std::string& name) {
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

} // namespace app
