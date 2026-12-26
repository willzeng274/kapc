#pragma once

#include <net/link.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace session {

enum class FileState : std::uint8_t {
  offered, // Nobody said yes yet.
  moving,
  done,
  declined,
  cancelled, // By one of the two.
  failed,    // A disk was full, a file was gone or the connection was lost.
};

[[nodiscard]] constexpr bool isOver(const FileState state) {
  return state != FileState::offered && state != FileState::moving;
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

// Sends files to the other computer when it wants them, and receives them. Goes on
// over many connections, but a file that was moving when one is lost has failed.
class FileShare {
public:
  FileShare();
  ~FileShare();

  // Oldest first.
  [[nodiscard]] std::vector<File> files() const;

  // False if there is no such file.
  bool offer(const std::filesystem::path& path, net::Link& link);
  // Writes next to the path, and moves it there when all has arrived.
  void accept(std::uint32_t id, const std::filesystem::path& path, net::Link& link);
  // Declines or cancels it.
  void stop(std::uint32_t id, bool sending, net::Link& link);
  // When the connection is lost.
  void failAll();

  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  struct Transfer;

  Transfer* find(std::uint32_t id, bool sending, FileState state);
  static void end(Transfer& transfer, FileState state, net::Link& link);
  void receive(Transfer& transfer, net::ByteView data, net::Link& link);
  void sendPart(Transfer& transfer, net::Link& link);

  std::vector<std::unique_ptr<Transfer>> transfers_;
  std::uint32_t lastId_{};
};

// What a file may be called here, whatever the other computer said.
[[nodiscard]] std::string safeName(std::string_view name);

} // namespace session
