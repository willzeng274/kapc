#pragma once

#include <net/crypto.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace kaplet {

// A version that others can get, for one kind of computer.
struct Release {
  std::string version;
  std::string file;
  net::Hash hash{}; // Of the file.
};

// The list that comes with each version has the version in its first line, and then one line for
// each kind of computer: its name, the file and the hash of that. Nothing if we did not sign the
// list, or if it has nothing for that kind.
[[nodiscard]] std::optional<Release> readRelease(std::string_view list, net::ByteView signature,
                                                 const net::Key& signer, std::string_view kind);

// Numbers with dots between them.
[[nodiscard]] bool isNewer(std::string_view version, std::string_view than);

// Gets the newest version and puts it in the place of this one. Says what it does, and throws if
// something does not work. Programs that run go on as they are until they start again.
void update();

// Puts what was downloaded in the place of this program.
void install(const std::filesystem::path& file);
// As it is called in the list. Empty if there is no version for this one.
[[nodiscard]] std::string_view kind();

} // namespace kaplet
