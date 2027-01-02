#include "adb.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

extern char** environ; // NOLINT(readability-redundant-declaration): macOS does not declare it.

namespace adb {
namespace {

constexpr std::uint16_t kPort = 5037; // Where every bridge listens.

std::string hex(const std::size_t number) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text(4, '0');
  for (std::size_t at = 0; at < text.size(); ++at) {
    text[text.size() - 1 - at] = kDigits[number >> 4 * at & 0xF];
  }
  return text;
}

std::array<std::byte, 4> little(const std::uint32_t number) {
  std::array<std::byte, 4> bytes{};
  for (std::size_t at = 0; at < bytes.size(); ++at) {
    bytes[at] = static_cast<std::byte>(number >> 8 * at);
  }
  return bytes;
}

std::filesystem::path program() {
  std::vector<std::filesystem::path> folders;
  if (const char* const path = std::getenv("PATH")) {
    std::istringstream all{path};
    for (std::string each; std::getline(all, each, ':');) {
      folders.emplace_back(each);
    }
  }
  if (const char* const sdk = std::getenv("ANDROID_HOME")) {
    folders.push_back(std::filesystem::path{sdk} / "platform-tools");
  }
  if (const char* const home = std::getenv("HOME")) { // Where Android Studio puts them.
    folders.push_back(std::filesystem::path{home} / "Library/Android/sdk/platform-tools");
    folders.push_back(std::filesystem::path{home} / "Android/Sdk/platform-tools");
  }
  // Programs that are not started from a terminal do not look there.
  folders.emplace_back("/opt/homebrew/bin");
  folders.emplace_back("/usr/local/bin");
  for (const auto& folder : folders) {
    std::error_code ignored;
    if (std::filesystem::exists(folder / "adb", ignored)) {
      return folder / "adb";
    }
  }
  return {};
}

} // namespace

Stream::Stream() : socket_{::socket(AF_INET, SOCK_STREAM, 0)} {
  sockaddr_in place{};
  place.sin_family = AF_INET;
  place.sin_port = htons(kPort);
  place.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::connect(socket_, reinterpret_cast<const sockaddr*>(&place), sizeof place) != 0) {
    ::close(socket_);
    throw Problem{"the Android Debug Bridge does not run"};
  }
  constexpr int kOn = 1; // A touch is small, and should not wait for more.
  setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, &kOn, sizeof kOn);
}
Stream::~Stream() {
  if (socket_ >= 0) {
    ::close(socket_);
  }
}
Stream::Stream(Stream&& other) noexcept : socket_{std::exchange(other.socket_, -1)} {}

void Stream::end() const {
  ::shutdown(socket_, SHUT_RDWR);
}

void Stream::write(const std::span<const std::byte> bytes) {
  for (std::size_t sent = 0; sent < bytes.size();) {
    const auto done = ::send(socket_, bytes.data() + sent, bytes.size() - sent, 0);
    if (done <= 0 && errno != EINTR) {
      throw Problem{"the phone is gone"};
    }
    sent += static_cast<std::size_t>(std::max<ssize_t>(done, 0));
  }
}

void Stream::read(const std::span<std::byte> bytes) {
  for (std::size_t got = 0; got < bytes.size();) {
    const auto done = ::recv(socket_, bytes.data() + got, bytes.size() - got, 0);
    if (done == 0 || (done < 0 && errno != EINTR)) {
      throw Problem{"the phone is gone"};
    }
    got += static_cast<std::size_t>(std::max<ssize_t>(done, 0));
  }
}

std::string Stream::readText(const std::size_t size) {
  std::string text(size, '\0');
  read(std::as_writable_bytes(std::span{text}));
  return text;
}

std::string Stream::readAll() {
  std::string all;
  std::array<char, 4096> part{}; // Any size will do.
  while (true) {
    const auto got = ::recv(socket_, part.data(), part.size(), 0);
    if (got > 0) {
      all.append(part.data(), static_cast<std::size_t>(got));
    } else if (got == 0 || errno != EINTR) {
      return all;
    }
  }
}

void Stream::expectOkay() {
  if (readText(4) != "OKAY") {
    throw Problem{readText(std::stoul(readText(4), nullptr, 16))};
  }
}

void Stream::ask(const std::string_view service) {
  write(hex(service.size()));
  write(service);
  expectOkay();
}

std::vector<Phone> phones() {
  Stream bridge;
  bridge.ask("host:devices");
  std::istringstream lines{bridge.readText(std::stoul(bridge.readText(4), nullptr, 16))};
  std::vector<Phone> all;
  std::string serial;
  for (std::string state; lines >> serial >> state;) {
    if (state == "device") { // Others wait for their owner, or are about to go.
      all.push_back({.serial = serial,
                     .isWireless = serial.find(':') != std::string::npos ||
                                   serial.find("._adb-tls") != std::string::npos});
    }
  }
  return all;
}

Stream connect(const std::string& serial, const std::string_view service) {
  Stream stream;
  stream.ask("host:transport:" + serial);
  stream.ask(service);
  return stream;
}

std::string run(const std::string& serial, const std::string_view command) {
  return connect(serial, "exec:" + std::string{command}).readAll();
}

void copy(const std::string& serial, const std::filesystem::path& from, const std::string_view to) {
  std::ifstream file{from, std::ios::binary};
  const std::string all{std::istreambuf_iterator<char>{file}, {}};
  if (all.empty()) {
    throw Problem{"a part of kapc is missing: " + from.string()};
  }
  constexpr std::size_t kMost = 64 * 1024; // The bridge takes no more at once.
  auto stream = connect(serial, "sync:");
  const auto say = [&](const std::string_view what, const std::size_t number) {
    stream.write(what);
    stream.write(little(static_cast<std::uint32_t>(number)));
  };
  const auto target = std::string{to} + ",33188"; // A plain file that everyone can read, 0100644.
  say("SEND", target.size());
  stream.write(target);
  for (std::size_t at = 0; at < all.size(); at += kMost) {
    const auto part = std::string_view{all}.substr(at, kMost);
    say("DATA", part.size());
    stream.write(part);
  }
  say("DONE", 0); // The time when it was changed, which nobody needs.
  if (stream.readText(4) != "OKAY") {
    throw Problem{"the phone does not take files"};
  }
}

void start() {
  const auto adb = program().string();
  if (adb.empty()) {
    return;
  }
  std::string name{"adb"};
  std::string what{"start-server"};
  std::array<char*, 3> words{name.data(), what.data(), nullptr};
  pid_t child{};
  posix_spawn_file_actions_t actions{};
  posix_spawn_file_actions_init(&actions);
  // What we write is for kapc.
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  if (posix_spawn(&child, adb.c_str(), &actions, nullptr, words.data(), environ) == 0) {
    int status{};
    waitpid(child, &status, 0);
  }
  posix_spawn_file_actions_destroy(&actions);
}

} // namespace adb
