#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// What the Android Debug Bridge of this computer does for other programs. It knows which phones
// there are, by cable or Wi-Fi, and each phone asks its owner whether to trust this computer.
// Its words are in docs/dev/services.md and docs/dev/sync.md of Android's packages/modules/adb.
namespace adb {

struct Problem : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// One connection, which first talks to the bridge and then to whatever was asked for.
class Stream {
public:
  Stream(); // To the bridge. Fails if it does not run.
  ~Stream();
  Stream(Stream&& other) noexcept;
  Stream& operator=(Stream&&) = delete;

  // Fails if it refuses.
  void ask(std::string_view service);
  void write(std::span<const std::byte> bytes);
  void write(std::string_view text) { write(std::as_bytes(std::span{text})); }
  // Exactly so many. Fails if the other side ended.
  void read(std::span<std::byte> bytes);
  [[nodiscard]] std::string readText(std::size_t size);
  [[nodiscard]] std::string readAll();
  // Reads and writes that wait elsewhere fail.
  void end() const;

private:
  void expectOkay();
  int socket_{-1};
};

struct Phone {
  std::string serial; // As the bridge calls it, which is its address if it is on Wi-Fi.
  bool isWireless{};
  bool operator==(const Phone&) const = default;
};
// Those that trust this computer.
[[nodiscard]] std::vector<Phone> phones();

// To something on a phone, such as "shell:ls".
[[nodiscard]] Stream connect(const std::string& serial, std::string_view service);
[[nodiscard]] std::string run(const std::string& serial, std::string_view command);
void copy(const std::string& serial, const std::filesystem::path& from, std::string_view to);

// Starts the bridge, if Google's platform tools are on this computer.
void start();

} // namespace adb
