#pragma once

#include <net/crypto.hpp>
#include <net/link.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace session {

enum class FileState : std::uint8_t {
  offered, // Nobody said yes yet.
  moving,
  waiting, // It was moving when the connection was lost, and goes on with the next.
  done,
  declined,
  cancelled, // By one of the two.
  failed,    // A disk was full, a file was gone or has changed, or one of the two started again.
};

[[nodiscard]] constexpr bool isOver(const FileState state) {
  return state != FileState::offered && state != FileState::moving && state != FileState::waiting;
}

struct File {
  std::uint32_t id{};
  bool sending{};
  std::string name;
  std::uint64_t size{};
  std::uint64_t moved{};
  FileState state{};
  std::filesystem::path path{}; // Where it is, or goes.
  bool operator==(const File&) const = default;
};

// What is needed to go on with one after this computer started again.
struct UnfinishedFile {
  std::uint32_t id{};
  bool sending{};
  bool accepted{};
  bool checks{};
  std::string name;
  std::uint64_t size{};
  std::filesystem::path path{};
  std::int64_t changedAt{}; // Of one that we send, when it was offered. As the system counts.
  bool operator==(const UnfinishedFile&) const = default;
};

// Sends files to the other computer when it wants them, and receives them. Goes on
// where it was after a connection was lost, or either computer started again.
class FileShare {
public:
  explicit FileShare(std::vector<UnfinishedFile> before = {});
  ~FileShare();
  // The same when it starts again. Until then, the parts that arrived stay on the disk.
  [[nodiscard]] std::vector<UnfinishedFile> unfinished() const;
  // Ends all of them, and deletes their parts.
  void forget();

  // Oldest first.
  [[nodiscard]] std::vector<File> files() const;

  // False if there is no such file.
  bool offer(const std::filesystem::path& path, net::Link& link);
  // Writes next to the path, and moves it there when all has arrived.
  void accept(std::uint32_t id, const std::filesystem::path& path, net::Link& link);
  // Declines or cancels it. There may be no connection.
  void stop(std::uint32_t id, bool sending, net::Link* link);
  // When the connection is lost, and when there is one again.
  void wait();
  void resume(net::Link& link);

  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  struct Transfer;

  Transfer* find(std::uint32_t id, bool sending, FileState state);
  static void end(Transfer& transfer, FileState state, net::Link* link);
  void onStillSending(const std::set<std::uint32_t>& ids, net::Link& link);
  void onResume(std::uint32_t id, std::uint64_t from, net::Link& link);
  void receive(Transfer& transfer, net::ByteView data, net::Link& link);
  // Once all of it has arrived.
  void check(Transfer& transfer, net::Link& link);
  void sendPart(Transfer& transfer, net::Link& link);
  static void sendHash(Transfer& transfer, net::Link& link);

  std::vector<std::unique_ptr<Transfer>> transfers_;
  // Not from the start, because the other computer may remember those from before a restart.
  std::uint32_t lastId_;
};

// What a file may be called here, whatever the other computer said.
[[nodiscard]] std::string safeName(std::string_view name);

} // namespace session
