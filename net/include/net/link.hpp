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
enum class Stream : std::uint8_t { input, control, video, bulk };
inline constexpr std::size_t kStreams = static_cast<std::size_t>(Stream::bulk) + 1;

struct MessageReceived {
  Stream stream{};
  Bytes message;
};
struct DatagramReceived {
  Bytes data;
};
using Event = std::variant<MessageReceived, DatagramReceived>;

// An encrypted connection between two computers, once they have agreed on keys.
// It does not touch the network or the clock, so tests decide what happens.
class Link {
public:
  Link(const Handshake::Ciphers& ciphers, Time now);
  ~Link();
  Link(Link&&) noexcept;
  Link& operator=(Link&&) noexcept;

  void send(Stream stream, ByteView message);
  // What still has to leave this computer. Something that can wait, or be left
  // out, should do so while this is large.
  [[nodiscard]] std::size_t unsent(Stream stream) const;
  // Sent once, and gone if it is lost. For sound, which is useless when it is
  // late. Goes before video.
  void sendDatagram(Bytes data);
  [[nodiscard]] static std::size_t largestDatagram();
  void close();

  // A packet from the network. False if it is not from the other side, or is a
  // copy of one that already arrived.
  [[nodiscard]] bool receive(ByteView packet, Time now);
  // About the last one that receive took.
  struct Arrival {
    bool isNewest{}; // None that was sent later arrived before it.
    std::optional<std::uint64_t> question{};
    std::optional<std::uint64_t> answer{};
    [[nodiscard]] bool isProbe() const { return question || answer; }
  };
  [[nodiscard]] const Arrival& arrival() const;
  // Packets that find out whether an address works. They go around everything that waits,
  // and only to that address.
  [[nodiscard]] Bytes probe(std::uint64_t number);
  [[nodiscard]] Bytes answerProbe(std::uint64_t number);
  // The next packet for the network, if one should go now.
  [[nodiscard]] std::optional<Bytes> takePacket(Time now);
  // When to call takePacket again if nothing else happens.
  [[nodiscard]] Time wakeAt() const;
  [[nodiscard]] std::optional<Event> takeEvent();

  // Packets take another way from now on, which may be slower or faster.
  void changeWay(Time now);
  // Someone begins to look at a picture. What a quiet connection seemed to carry says little.
  void beginToShow(Time now);
  // Sends something soon, also if there is nothing to say.
  void ask();
  // Something that was sent is not confirmed yet.
  [[nodiscard]] bool isWaiting() const;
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
    Time heardAt{}; // When anything arrived last.
  };
  [[nodiscard]] Statistics statistics() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace net
