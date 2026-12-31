#pragma once

#include <net/crypto.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace net {

// Why there is no connection to a relay.
enum class TunnelEnd : std::uint8_t {
  lost,        // It was open before.
  unreachable, // Or it is no relay.
  crowded,     // Too many computers behind the same address, or too many tries.
  full,
};

// A WebSocket (RFC 6455) that carries binary messages, through every router that lets people
// use the web. It connects, sends and receives on a thread of its own.
class Tunnel {
public:
  struct Events {
    // Called on that thread.
    std::function<void(Bytes)> onMessage;
    // Once, also if it never connected. Nothing comes after it.
    std::function<void(TunnelEnd)> onClosed;
    // Where a relay can be reached without the way through the internet, if it says so.
    std::function<void(std::string)> onNear{};
    // It is open, before anything else arrives. Not on Windows.
    std::function<void()> onOpen{};
  };
  virtual ~Tunnel() = default;
  // From any thread, also before it is connected. Dropped if too much waits already, because
  // what waits longer only makes everything late.
  virtual void send(Bytes message) = 0;
};

using OpenTunnel = std::function<std::unique_ptr<Tunnel>(const std::string& url, Tunnel::Events)>;
// The address starts with https:// or http://.
// It goes to near instead if that is not empty, but still asks for the relay at the url.
[[nodiscard]] std::unique_ptr<Tunnel> openTunnel(const std::string& url, Tunnel::Events events,
                                                 const std::string& near = {});
// Of an answer over HTTP that is not a WebSocket.
[[nodiscard]] constexpr TunnelEnd toEnd(const int status) {
  // From the list of answers of HTTP.
  constexpr int kTooMany = 429;
  constexpr int kNoRoom = 503;
  return status == kTooMany  ? TunnelEnd::crowded
         : status == kNoRoom ? TunnelEnd::full
                             : TunnelEnd::unreachable;
}

// What waits for the network. At 10 Mbit/s that takes 0.1 s, and what is older is of no use.
inline constexpr std::size_t kMostInTunnel = 128 * 1024;

} // namespace net
