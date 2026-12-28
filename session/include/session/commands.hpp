#pragma once

#include <net/link.hpp>
#include <shell/command.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace session {

using CommandId = std::array<std::uint8_t, 16>;

// The commands that another computer runs here. They go on while the connection is lost, and
// each is only started once, whatever happens.
class CommandHost {
public:
  struct Parts {
    shell::Start start = shell::start;
    // On another thread, when there is something for update.
    std::function<void()> wake;
    // Remembers it for good. False if it was there already.
    std::function<bool(const CommandId&)> isFirstTime;
  };
  explicit CommandHost(Parts parts);
  ~CommandHost();

  // Ends all that go on when this is taken back.
  void allow(bool on);
  void stopAll();
  // The first that waits until someone allows it.
  [[nodiscard]] std::optional<std::string> waiting() const;
  // Nobody will. Whoever sent them hears of it.
  void refuse();
  [[nodiscard]] std::vector<std::string> running() const;
  // What was started since the last call.
  [[nodiscard]] std::vector<std::string> started() { return std::exchange(started_, {}); }

  // A new connection. The other side asks for what it still needs.
  void reconnect();
  bool on(net::ByteView message);
  // Without a link while there is no connection.
  void update(net::Link* link, net::Time now);

private:
  struct Running;
  Running* find(const CommandId& id);
  void begin(Running& running);

  const Parts parts_;
  bool isAllowed_{};
  std::vector<std::unique_ptr<Running>> all_;
  std::vector<std::string> started_;
};

// A command on the other computer.
struct Order {
  CommandId id{};
  shell::Wish wish{};
  std::string output{}; // The end of it, if it was too much.
  std::uint64_t from{}; // How much is missing before that.
  bool waits{};         // For someone there who allows it.
  enum class State : std::uint8_t { sent, running, exited, stopped, notStarted, unknown };
  State state{};
  int code{};
  std::string why{};
  net::Time overAt{};
  [[nodiscard]] bool isOver() const { return state > State::running; }
};

class CommandGuest {
public:
  // The same id again only follows the first. Without a command it can only do that.
  const Order& run(const CommandId& id, const shell::Wish& wish, net::Link* link);
  void stop(const CommandId& id, net::Link& link);
  // After every new connection.
  void reconnect(net::Link& link);
  // The one that it was about.
  const Order* on(net::ByteView message, net::Time now);
  // Drops what was over long ago.
  void update(net::Time now);
  [[nodiscard]] const Order* find(const CommandId& id) const;

private:
  Order* find(const CommandId& id);
  static void send(const Order& order, net::Link& link);
  std::vector<std::unique_ptr<Order>> all_;
};

} // namespace session
