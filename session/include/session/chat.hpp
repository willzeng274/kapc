#pragma once

#include <net/link.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace session {

struct Said {
  // Microseconds since 1970, and one more than the one before if there were two.
  std::uint64_t id{};
  bool byUs{};
  bool arrived{}; // Always, if it is not by us.
  std::string text;
  bool operator==(const Said&) const = default;
};

// What two computers wrote to each other, to be stored.
struct Talk {
  std::vector<Said> said{};
  // The newest there ever was, also after said was cleared.
  std::uint64_t lastOurs{};
  std::uint64_t lastTheirs{};
  bool operator==(const Talk&) const = default;
};

// Goes on over many connections. Each message is there once and in order, however
// often a connection is lost.
class Chat {
public:
  explicit Chat(Talk talk = {}) : talk_{std::move(talk)} {}

  [[nodiscard]] const Talk& talk() const { return talk_; }
  // Without a link it is sent once there is one.
  void say(std::string text, net::Link* link);
  // Only on this computer.
  void clear() { talk_.said.clear(); }

  // Call it for each new connection.
  void start(net::Link& link);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);

private:
  Talk talk_;
};

} // namespace session
