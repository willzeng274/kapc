#pragma once

#include <net/address.hpp>
#include <net/crypto.hpp>
#include <net/link.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace net {

// A proxy puts an address in front of a packet, of at most this size.
inline constexpr std::size_t kMostInFront = 22;

// Carries single packets, any of which may get lost. This is a Socket, or a network
// that a test made up, with its own clock.
class Wire {
public:
  virtual ~Wire() = default;

  [[nodiscard]] virtual std::uint16_t port() const = 0;
  // A packet that cannot be sent now is dropped, like any other lost packet.
  virtual void send(const Address& to, ByteView packet) = 0;

  struct Received {
    Address from;
    Bytes packet;
  };
  [[nodiscard]] virtual std::optional<Received> receive() = 0;

  // To every computer on the local networks that listens to the same port. False
  // if no network can do that.
  virtual bool sendToAll(std::uint16_t port, ByteView packet) = 0;

  // Where others may reach this computer: on its networks, and as the routers show it to the
  // internet. Guesses, which change. Wakes when it learns something.
  enum class Outside : std::uint8_t {
    off,
    keep, // What was opened for others stays open.
    look,
  };
  virtual void setOutside(Outside /*outside*/) {}
  [[nodiscard]] virtual std::vector<Address> outside() { return {}; }

  // Another number each time that the addresses of this computer changed, so everything that was
  // known about ways to others may be wrong.
  [[nodiscard]] virtual std::uint64_t network() { return 0; }

  // Returns when a packet arrived, at the given time, or after wake. True if it
  // was wake.
  virtual bool wait(Time until) = 0;
  // From any thread.
  virtual void wake() = 0;

  [[nodiscard]] virtual Time now() const = 0;
  // One that nobody else can guess.
  [[nodiscard]] virtual std::uint32_t pickNumber() = 0;
};

} // namespace net
