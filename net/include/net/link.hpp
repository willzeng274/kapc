#pragma once

#include <net/crypto.hpp>
#include <net/handshake.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace net {

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;

// Every IPv6 network carries packets of 1280 bytes (RFC 8200), and so does
// Tailscale. An IPv6 header takes 40 of them and a UDP header 8.
inline constexpr std::size_t kLargestPacket = 1280 - 40 - 8;
// An endpoint puts its own bytes in front of what a link sends.
inline constexpr std::size_t kAddressing = 1 + sizeof(std::uint32_t);

// Messages in one stream arrive in order. Streams do not wait for each other,
// and the first ones are sent first.
enum class Stream : std::uint8_t { input, control, bulk };
inline constexpr std::size_t kStreams = 3;

struct MessageReceived {
  Stream stream{};
  Bytes message;
};
struct DatagramReceived {
  Bytes data;
};
// What happened to a datagram that was sent.
struct DatagramArrived {
  std::uint64_t id{};
};
struct DatagramLost {
  std::uint64_t id{};
};
using Event = std::variant<MessageReceived, DatagramReceived, DatagramArrived, DatagramLost>;

// An encrypted connection between two computers, once they have agreed on keys.
// It does not touch the network or the clock, so tests decide what happens.
class Link {
public:
  Link(const Handshake::Ciphers& ciphers, Time now);
  ~Link();
  Link(Link&&) noexcept;
  Link& operator=(Link&&) noexcept;

  void send(Stream stream, ByteView message);
  // Datagrams go after input and control, and before bulk. An event says what
  // became of it, using the id.
  void sendDatagram(std::uint64_t id, Bytes data);
  [[nodiscard]] static std::size_t largestDatagram();
  void close();

  // A packet from the network. False if it is not from the other side, or is a
  // copy of one that already arrived.
  [[nodiscard]] bool receive(ByteView packet, Time now);
  // The next packet for the network, if one should go now.
  [[nodiscard]] std::optional<Bytes> takePacket(Time now);
  // When to call takePacket again if nothing else happens.
  [[nodiscard]] Time wakeAt() const;
  [[nodiscard]] std::optional<Event> takeEvent();

  // The other side said goodbye, broke the rules or was silent for too long.
  [[nodiscard]] bool isClosed() const;

  struct Statistics {
    std::chrono::microseconds roundTrip{};
    // How fast to send. Give a video encoder this, less what else is sent.
    double bytesPerSecond{};
    // How long packets wait in a queue on the way.
    std::chrono::microseconds waiting{};
    std::uint64_t packetsSent{};
    std::uint64_t packetsLost{};
    // Waiting to be sent or to arrive, in streams.
    std::size_t bytesWaiting{};
  };
  [[nodiscard]] Statistics statistics() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace net
