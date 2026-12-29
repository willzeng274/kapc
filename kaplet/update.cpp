#include "update.hpp"

#include <net/download.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <span>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace kaplet {
namespace {

namespace fs = std::filesystem;

// Another one can be named to try a version before others get it. It has to be signed all the same.
std::string releases() {
  const char* const other = std::getenv("KAPC_RELEASES");
  return other == nullptr ? "https://github.com/willzeng274/kapc/releases/latest/download/" : other;
}

// The other half is in the keychain of whoever makes the versions. The same as SUPublicEDKey in
// app/package/updates.plist.
constexpr std::array<unsigned char, net::kKeySize> kSigner{
    0xe2, 0x04, 0x07, 0x09, 0x8f, 0x3d, 0xd4, 0xa2, 0x6c, 0x6c, 0x61, 0xb9, 0x82, 0xb6, 0xa4, 0xe0,
    0x16, 0xa6, 0xbd, 0x45, 0x99, 0x71, 0xaf, 0xaf, 0x07, 0xe0, 0xe1, 0x10, 0x89, 0x58, 0x30, 0x21};

class TemporaryFolder {
public:
  TemporaryFolder()
      : path_{fs::temp_directory_path() / ("kaplet-" + std::to_string(std::random_device{}()))} {
    fs::create_directory(path_);
  }
  ~TemporaryFolder() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  TemporaryFolder(const TemporaryFolder&) = delete;
  TemporaryFolder& operator=(const TemporaryFolder&) = delete;

  [[nodiscard]] const fs::path& path() const { return path_; }

private:
  fs::path path_;
};

constexpr const char* kList = "versions.txt";
constexpr const char* kSignature = "versions.txt.sig";

std::string read(const fs::path& path) {
  std::ifstream file{path, std::ios::binary};
  return {std::istreambuf_iterator<char>{file}, {}};
}

void get(const std::string& name, const fs::path& folder) {
  if (!net::download(releases() + name, folder / name)) {
    throw std::runtime_error{name + " could not be downloaded"};
  }
}

net::ByteView bytes(const std::string_view text) {
  return std::as_bytes(std::span{text.data(), text.size()});
}

bool readHash(const std::string_view text, net::Hash& hash) {
  bool isRight = text.size() == 2 * hash.size();
  for (std::size_t at = 0; isRight && at < hash.size(); ++at) {
    unsigned value{};
    const auto* const from = text.data() + 2 * at;
    isRight = std::from_chars(from, from + 2, value, 16).ptr == from + 2;
    hash[at] = static_cast<std::byte>(value);
  }
  return isRight;
}

} // namespace

std::optional<Release> readRelease(const std::string_view list, const net::ByteView signature,
                                   const net::Key& signer, const std::string_view kind) {
  if (!net::isSignedBy(signer, bytes(list), signature)) {
    return std::nullopt;
  }
  std::istringstream lines{std::string{list}};
  Release release;
  lines >> release.version;
  std::string hash;
  for (std::string each; lines >> each >> release.file >> hash;) {
    // Only a name, so that nothing lands in another folder.
    if (each == kind && fs::path{release.file}.filename() == release.file) {
      return readHash(hash, release.hash) ? std::optional{release} : std::nullopt;
    }
  }
  return std::nullopt;
}

bool isNewer(const std::string_view version, const std::string_view than) {
  const auto numbers = [](const std::string_view text) {
    std::vector<int> result;
    std::istringstream parts{std::string{text}};
    for (std::string part; std::getline(parts, part, '.');) {
      int number{};
      std::from_chars(part.data(), part.data() + part.size(), number);
      result.push_back(number);
    }
    return result;
  };
  return numbers(version) > numbers(than);
}

namespace {

// What the list in a folder has for this computer. Nothing if that is not newer than this one.
std::optional<Release> newerIn(const fs::path& folder) {
  if (kind().empty()) {
    throw std::runtime_error{"there are no finished versions for this kind of computer"};
  }
  net::Key signer;
  std::ranges::transform(kSigner, signer.begin(), [](const auto each) { return std::byte{each}; });
  const auto list = read(folder / kList);
  const auto signature = read(folder / kSignature);
  auto release = readRelease(list, bytes(signature), signer, kind());
  if (!release) {
    throw std::runtime_error{"the list of versions is damaged, or has none for this computer"};
  }
  return isNewer(release->version, KAPC_VERSION) ? std::move(release) : std::nullopt;
}

bool isWhole(const Release& release, const fs::path& folder) {
  return net::hash(bytes(read(folder / release.file))) == release.hash;
}

// Nothing if this is the newest already.
std::optional<Release> download(const fs::path& folder) {
  get(kList, folder);
  get(kSignature, folder);
  auto release = newerIn(folder);
  if (!release) {
    std::cout << "This is the newest version, " << KAPC_VERSION << ".\n";
    return std::nullopt;
  }
  std::cout << "Getting version " << release->version << ".\n";
  get(release->file, folder);
  if (!isWhole(*release, folder)) {
    throw std::runtime_error{release->file + " is damaged"};
  }
  return release;
}

} // namespace

bool update() {
  const TemporaryFolder folder;
  const auto release = download(folder.path());
  if (!release) {
    return false;
  }
  install(folder.path() / release->file);
  std::cout << "Version " << release->version
            << " is installed. Start kapc and kaplet again to use it.\n";
  return true;
}

bool prepare(const fs::path& folder) {
  const TemporaryFolder fresh;
  const auto release = download(fresh.path());
  if (!release) {
    return false;
  }
  fs::remove_all(folder);
  fs::create_directories(folder);
  for (const auto& name : {release->file, std::string{kSignature}, std::string{kList}}) {
    fs::copy_file(fresh.path() / name, folder / name); // The list last, so that it means all.
  }
  std::cout << "Version " << release->version << " is ready.\n";
  return true;
}

bool applyPrepared(const fs::path& folder) {
  if (!fs::exists(folder / kList)) {
    return false;
  }
  // Out of the way first. What cannot be installed is not tried again at each start.
  const TemporaryFolder here;
  for (const auto& each : fs::directory_iterator{folder}) {
    fs::copy_file(each.path(), here.path() / each.path().filename());
  }
  fs::remove_all(folder);
  const auto release = newerIn(here.path());
  if (!release) {
    return false;
  }
  if (!isWhole(*release, here.path())) {
    throw std::runtime_error{release->file + " is damaged"};
  }
  install(here.path() / release->file);
  return true;
}

} // namespace kaplet
