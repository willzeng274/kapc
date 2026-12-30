#pragma once

#include <net/wire.hpp>

#include <memory>
#include <string>
#include <vector>

namespace net {

// Finds out where others may reach a socket. It asks servers on the internet what they see
// (STUN, RFC 8489) and the router at home for a port (PCP, NAT-PMP or UPnP). The questions
// leave through the same socket as everything else, because a router gives each its own port.
class OutsideWire final : public Wire {
public:
  // As host:port. Anyone may use these, and they learn no more than an address.
  static std::vector<std::string> usualServers();

  OutsideWire(std::unique_ptr<Wire> wire, std::vector<std::string> servers, bool asksRouter);
  ~OutsideWire() override;

  void setOutside(Outside outside) override;
  [[nodiscard]] std::vector<Address> outside() override;

  [[nodiscard]] std::uint16_t port() const override { return wire_->port(); }
  void send(const Address& to, ByteView packet) override { wire_->send(to, packet); }
  [[nodiscard]] std::optional<Received> receive() override;
  bool sendToAll(std::uint16_t port, ByteView packet) override {
    return wire_->sendToAll(port, packet);
  }
  bool wait(Time until) override;
  void wake() override;
  [[nodiscard]] Time now() const override { return wire_->now(); }
  [[nodiscard]] std::uint32_t pickNumber() override { return wire_->pickNumber(); }
  [[nodiscard]] std::uint64_t network() override { return wire_->network(); }

private:
  class Scout;
  class RouterPort;
  struct Server;
  // Whether it is an answer of a server, and not for anyone else.
  bool takeAnswer(const Received& received);
  void ask();

  std::unique_ptr<Wire> wire_;
  const std::vector<std::string> names_;
  const bool asksRouter_;
  Outside outside_{Outside::off};
  std::vector<Server> servers_;
  std::unique_ptr<Scout> scout_;
  std::unique_ptr<RouterPort> routerPort_;
};

} // namespace net
