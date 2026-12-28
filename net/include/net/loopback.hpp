#pragma once

#include <net/crypto.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace net {

// Connections (TCP) with other programs on this computer, on a thread of its own. Nothing
// leaves the computer or comes in, because only 127.0.0.1 and ::1 are used.
class Loopback {
public:
  using Id = std::uint32_t;
  struct Event {
    enum class What : std::uint8_t {
      came,    // Someone connected to the port.
      arrived, // data
      written, // So many bytes, that someone gave to write.
      ended,   // The program will not say more, but may still listen.
      gone,    // The connection is over, or did not work. Nothing comes after it.
    };
    What what{};
    Id id{};
    std::uint16_t port{};
    Bytes data{};
    std::size_t size{};
  };

  // Called on that thread when there are events.
  explicit Loopback(std::function<void()> wake);
  ~Loopback();

  // False if another program has the port.
  [[nodiscard]] bool listen(std::uint16_t port);
  void stopListening(std::uint16_t port);
  // To a program that listens to the port.
  void connect(Id id, std::uint16_t port);

  // Reads no more than that from it in all, until this is called again.
  void mayRead(Id id, std::size_t more);
  void write(Id id, Bytes data);
  void end(Id id); // After everything is written.
  // The same, and whatever the program still says does not matter.
  void leave(Id id);
  void drop(Id id);

  [[nodiscard]] std::vector<Event> takeEvents();

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace net
