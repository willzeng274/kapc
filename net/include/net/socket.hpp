#pragma once

#include <net/address.hpp>
#include <net/crypto.hpp>
#include <net/link.hpp>

#include <cstdint>
#include <memory>
#include <optional>

namespace net {

// Sends and receives single packets over UDP.
class Socket {
public:
  // Port 0 takes any that is free. Nothing if the port is in use.
  [[nodiscard]] static std::optional<Socket> open(std::uint16_t port);
  ~Socket();
  Socket(Socket&&) noexcept;
  Socket& operator=(Socket&&) noexcept;

  [[nodiscard]] std::uint16_t port() const;

  // A packet that cannot be sent now is dropped, like any other lost packet.
  void send(const Address& to, ByteView packet);

  struct Received {
    Address from;
    Bytes packet;
  };
  [[nodiscard]] std::optional<Received> receive();

  // To every computer on the local networks that listens to the same port. False
  // if no network can do that.
  bool sendToAll(std::uint16_t port, ByteView packet);

  // Returns when a packet arrived, at the given time, or after wake. True if it
  // was wake.
  bool wait(Time until);
  // From any thread.
  void wake();

private:
  struct State;
  explicit Socket(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

} // namespace net
