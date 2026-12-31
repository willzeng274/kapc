#pragma once

#include <input/injector.hpp>
#include <net/link.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace session {

// Uses the mouse and keyboard of another computer.
class Controller {
public:
  struct Place {
    std::uint32_t screen{};
    // From 0 at the left and top to 1 at the right and bottom.
    double x{};
    double y{};
  };

  void take(net::Link& link);
  void stop(net::Link& link);
  // Nothing until the other computer answered.
  [[nodiscard]] std::optional<bool> allowed() const { return allowed_; }
  // Someone there can allow only one of them.
  [[nodiscard]] bool mayUseMouse() const { return mayUseMouse_; }
  [[nodiscard]] bool mayUseKeys() const { return mayUseKeys_; }

  // How many times we moved the mouse since we have it.
  [[nodiscard]] std::uint32_t moves() const { return moves_ + (place_ ? 1 : 0); }

  // Clicks that came too late there, since the last call.
  [[nodiscard]] std::uint32_t clicksLeftOut() { return std::exchange(clicksLeftOut_, 0); }

  // Everything that was sent, since the last call.
  [[nodiscard]] int sentLately() { return std::exchange(sent_, 0); }

  // Only the newest place is sent when the network is busy.
  void move(const Place& place, net::Link& link);
  // How far, for games. All of it is sent, but together when the network is busy.
  void moveBy(double right, double down, net::Link& link);
  void button(input::Button button, bool down, int clicks, net::Link& link);
  void key(input::Key key, bool down, net::Link& link);
  // Before the first key. Otherwise Caps Lock would stay the other way round.
  void setLocks(const input::Locks& locks, net::Link& link);
  // Sends a move that still waits.
  void sendMove(net::Link& link);
  // UTF-8. Lines and tabs in it are pressed as keys.
  void write(const std::string& text, net::Link& link);
  void scroll(int right, int down, bool smooth, net::Link& link);
  void pinch(input::Phase phase, double larger, net::Link& link);
  void swipe(const input::SwipeMove& move, net::Link& link);

  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  void update(net::Link& link);

private:
  std::optional<bool> allowed_;
  bool mayUseMouse_{true};
  bool mayUseKeys_{true};
  std::uint32_t moves_{};
  void sendPlace(net::Link& link);
  std::optional<Place> place_; // Not sent yet.
  double right_{};             // The same.
  double down_{};
  std::uint32_t clicksLeftOut_{};
  int sent_{};
};

} // namespace session
