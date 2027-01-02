#pragma once

#include <net/link.hpp>
#include <net/loopback.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace session {

// The connections of programs that go through a link, in both directions.
class Pipes {
public:
  // Whether the ports are on this side.
  Pipes(const bool hasPorts, std::function<void()> wake)
      : hasPorts_{hasPorts}, wake_{std::move(wake)} {}

  // Made when it is first needed, because it has a thread.
  net::Loopback& loopback();
  [[nodiscard]] bool isUsed() const { return loopback_ != nullptr; }
  void begin(net::Loopback::Id id, std::uint16_t port);
  [[nodiscard]] bool has(net::Loopback::Id id) const { return ports_.contains(id); }
  [[nodiscard]] std::size_t count(std::uint16_t port) const;
  // Those of one port, or all. With a link, the other side hears of it.
  void drop(std::optional<std::uint16_t> port, net::Link* link);
  bool on(net::ByteView message);
  // Asks whether a program may connect to a port here.
  void update(net::Link& link, const std::function<bool(std::uint16_t port)>& mayCome);

private:
  const bool hasPorts_;
  const std::function<void()> wake_;
  std::map<net::Loopback::Id, std::uint16_t> ports_;
  std::unique_ptr<net::Loopback> loopback_;
};

// What a phone says that its port is for, when it leads to the phone itself. Whoever connects to it
// first says which of the ports there they want, with 2 bytes, the higher one first. Only a
// computer that shares phones takes it, and does so without asking, because it opens nothing of its
// own.
inline constexpr const char* kWayToPhone = "kapc: the way to this phone";

// Ports of this computer that lead to another one. Only programs here reach them.
class PortHost {
public:
  explicit PortHost(std::function<void()> wake) : pipes_{true, std::move(wake)} {}

  struct Wanted {
    std::uint16_t port{};
    std::string what{}; // What it is for, as the other computer says.
    bool operator==(const Wanted&) const = default;
  };
  void allow(const std::vector<std::uint16_t>& ports);
  // The first that waits until someone allows it.
  [[nodiscard]] std::optional<Wanted> waiting() const;
  void refuse();
  [[nodiscard]] std::vector<std::uint16_t> open() const;
  // Since the last call.
  [[nodiscard]] std::vector<std::uint16_t> opened() { return std::exchange(opened_, {}); }
  // The connection is over. What was open is asked for again with the next.
  void close();

  bool on(net::ByteView message, net::Time now);
  // Returns when to call it again.
  net::Time update(net::Link& link, net::Time now);

private:
  enum class State : std::uint8_t { waits, open, refused, taken, closed };
  struct Port {
    std::string what;
    std::chrono::seconds idle{};
    State state{};
    net::Time usedAt{};
    bool isTold{};
  };
  void begin(std::uint16_t number, Port& port, net::Time now);

  Pipes pipes_;
  std::set<std::uint16_t> allowed_;
  std::map<std::uint16_t, Port> ports_;
  std::vector<std::uint16_t> opened_;
  net::Time now_{};
};

// Ports of another computer that lead here.
class PortGuest {
public:
  explicit PortGuest(std::function<void()> wake) : pipes_{false, std::move(wake)} {}

  enum class State : std::uint8_t { asked, waits, open, refused, taken, closed };
  struct Port {
    std::uint16_t target{}; // Here.
    std::string what{};
    std::chrono::seconds idle{};
    State state{};
    bool operator==(const Port&) const = default;
  };
  void open(std::uint16_t number, const Port& port, net::Link* link);
  void close(std::uint16_t number, net::Link* link);
  [[nodiscard]] const std::map<std::uint16_t, Port>& ports() const { return ports_; }
  // After every new connection.
  void reconnect(net::Link& link);

  // Whether something about a port changed.
  struct Heard {
    bool isOurs{};
    bool isNews{};
  };
  Heard on(net::ByteView message, net::Link& link);
  void update(net::Link& link);

private:
  static void ask(std::uint16_t number, const Port& port, net::Link& link);
  Pipes pipes_;
  std::map<std::uint16_t, Port> ports_;
};

} // namespace session
