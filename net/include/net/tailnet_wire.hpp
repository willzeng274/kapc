#pragma once

#include <net/wire.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace net {

// Tailscale can run without a network interface of its own, where nobody may add one.
// Then what others send still arrives as usual, but the way to them leads through a
// proxy that it has on this computer (SOCKS 5, RFC 1928). This finds that by itself,
// also when Tailscale starts later, and uses it for addresses of a tailnet.
class TailnetWire final : public Wire {
public:
  // As in the examples of Tailscale.
  static constexpr std::uint16_t kUsualPort = 1055;

  // With always, also if this computer has an address in a tailnet itself.
  explicit TailnetWire(std::unique_ptr<Wire> wire, std::uint16_t proxyPort = kUsualPort,
                       bool always = false);
  ~TailnetWire() override;

  // Whether there is a proxy, and it is needed.
  [[nodiscard]] bool usesProxy() const;

  [[nodiscard]] std::uint16_t port() const override { return wire_->port(); }
  void send(const Address& to, ByteView packet) override;
  [[nodiscard]] std::optional<Received> receive() override;
  bool sendToAll(std::uint16_t port, ByteView packet) override {
    return wire_->sendToAll(port, packet);
  }
  void setOutside(Outside outside) override { wire_->setOutside(outside); }
  [[nodiscard]] std::vector<Address> outside() override { return wire_->outside(); }
  bool wait(Time until) override { return wire_->wait(until); }
  void wake() override { wire_->wake(); }
  [[nodiscard]] Time now() const override { return wire_->now(); }
  [[nodiscard]] std::uint32_t pickNumber() override { return wire_->pickNumber(); }
  [[nodiscard]] std::uint64_t network() override { return wire_->network(); }

private:
  class Proxy;
  std::unique_ptr<Wire> wire_;
  std::unique_ptr<Proxy> proxy_;
};

// Whether Tailscale gives out such addresses.
[[nodiscard]] bool isInTailnet(const Address& address);
// The same for a name or an address, without looking it up.
[[nodiscard]] bool isInTailnet(const std::string& host);

} // namespace net
