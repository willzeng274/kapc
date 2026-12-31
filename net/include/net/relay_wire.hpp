#pragma once

#include <net/wire.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace net {

class Tunnel;
enum class TunnelEnd : std::uint8_t;

// Reaches computers behind any router. Both keep a connection to a relay, which passes packets
// on and cannot read them, because they are encrypted already. A computer has an address there
// that looks like any other, starts with fd6b:6170, and stays the same.
class RelayWire final : public Wire {
public:
  struct Relay {
    std::string url;
    // Makes the address. Whoever knows it can take the place of this computer there, but not
    // pretend to be it.
    Key secret{};
  };
  RelayWire(std::unique_ptr<Wire> wire, Relay relay);
  ~RelayWire() override;

  // Where others reach this computer. Nothing while there is no connection. From any thread.
  [[nodiscard]] std::optional<Address> address() const;
  // Why there is none, once it was tried. From any thread.
  enum class Problem : std::uint8_t { unreachable, crowded, full };
  [[nodiscard]] std::optional<Problem> problem() const;
  // Others call this computer there. Otherwise it only connects once it calls someone. On the
  // thread that waits.
  void beCalled(bool on) { isCalled_ = on; }
  // Goes to another relay, if it is not there already. On the thread that waits.
  void meetAt(const std::string& url);

  [[nodiscard]] std::uint16_t port() const override { return wire_->port(); }
  void send(const Address& to, ByteView packet) override;
  [[nodiscard]] std::optional<Received> receive() override;
  bool sendToAll(std::uint16_t port, ByteView packet) override {
    return wire_->sendToAll(port, packet);
  }
  void setOutside(Outside outside) override { wire_->setOutside(outside); }
  [[nodiscard]] std::vector<Address> outside() override { return wire_->outside(); }
  bool wait(Time until) override;
  void wake() override;
  [[nodiscard]] Time now() const override { return wire_->now(); }
  [[nodiscard]] std::uint32_t pickNumber() override { return wire_->pickNumber(); }
  [[nodiscard]] std::uint64_t network() override { return wire_->network(); }

private:
  struct Arrivals;
  std::unique_ptr<Tunnel> open(const std::string& near);
  void connect();
  // The relay can say that there is a shorter way to it, as at home. That one is tried next to the
  // usual one, which goes on until it works. The newest connection gets the packets.
  void comeNearer();
  void look();

  std::unique_ptr<Wire> wire_;
  Relay relay_;
  std::unique_ptr<Arrivals> arrivals_;
  std::unique_ptr<Tunnel> tunnel_;
  std::unique_ptr<Tunnel> nearer_; // Until it works, or does not.
  Time tryAgainAt_{};
  Clock::duration tryAgainAfter_;
  Time tryNearerAt_{};
  Clock::duration tryNearerAfter_{};
  Time usedAt_{};
  Time connectedAt_{};
  std::uint64_t network_{};
  bool isCalled_{};
};

// Whether a relay gives out such addresses.
[[nodiscard]] bool isAtRelay(const Address& address);

} // namespace net
