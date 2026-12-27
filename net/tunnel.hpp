#pragma once

#include <net/crypto.hpp>

#include <functional>
#include <memory>
#include <string>

namespace net {

// A WebSocket (RFC 6455) that carries binary messages, through every router that lets people
// use the web. It connects, sends and receives on a thread of its own.
class Tunnel {
public:
  struct Events {
    // Called on that thread.
    std::function<void(Bytes)> onMessage;
    // Once, also if it never connected. Nothing comes after it.
    std::function<void()> onClosed;
  };
  virtual ~Tunnel() = default;
  // From any thread, also before it is connected. Dropped if too much waits already, because
  // what waits longer only makes everything late.
  virtual void send(Bytes message) = 0;
};

using OpenTunnel = std::function<std::unique_ptr<Tunnel>(const std::string& url, Tunnel::Events)>;
// The address starts with https:// or http://.
[[nodiscard]] std::unique_ptr<Tunnel> openTunnel(const std::string& url, Tunnel::Events events);

inline constexpr std::size_t kMostInTunnel = 128 * 1024;

} // namespace net
