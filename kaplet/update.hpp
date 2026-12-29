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
// something does not work. Programs that run go on as they are until they start again. False if
// this is the newest already.
bool update();
// The same in two steps, so that kapc can wait until someone wants to start again. The first only
// downloads into a folder. The second looks once more whether we signed it, puts it in place, and
// removes the folder in any case.
bool prepare(const std::filesystem::path& folder);
bool applyPrepared(const std::filesystem::path& folder);
// How kaplet ends for kapc if either of them did something.
inline constexpr int kUpdated = 10;
inline constexpr const char* kPrepare = "--prepare";
inline constexpr const char* kApply = "--apply";

// Whether something put another version in the place of this program since it started, such as the
// system on Linux. Always false where the program would have been moved instead.
[[nodiscard]] bool wasReplaced();
// Whether update works without asking anyone for a password.
[[nodiscard]] bool canUpdateAlone();

// Puts what was downloaded in the place of this program.
void install(const std::filesystem::path& file);
// As it is called in the list. Empty if there is no version for this one.
[[nodiscard]] std::string_view kind();

} // namespace kaplet
