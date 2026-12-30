#pragma once

#include <net/wire.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

namespace net {

// Sends and receives packets over UDP.
class Socket final : public Wire {
public:
  // Longer than any connection lives without an answer.
  static constexpr std::chrono::milliseconds kPatience{20'000};
  // Port 0 takes any that is free. Nothing if the port is in use. When it sends for so long
  // without hearing anything, it starts anew on the same port. Filters of macOS, such as
  // firewalls and VPNs, can hold back everything of a socket for good, for example after a
  // network adapter was unplugged, and never say so.
  [[nodiscard]] static std::optional<Socket> open(std::uint16_t port,
                                                  std::chrono::milliseconds patience = kPatience);
  ~Socket() override;
  Socket(Socket&&) noexcept;
  Socket& operator=(Socket&&) noexcept;

  [[nodiscard]] std::uint16_t port() const override;
  void send(const Address& to, ByteView packet) override;
  [[nodiscard]] std::optional<Received> receive() override;
  bool sendToAll(std::uint16_t port, ByteView packet) override;
  bool wait(Time until) override;
  void wake() override;
  [[nodiscard]] Time now() const override { return Clock::now(); }
  [[nodiscard]] std::uint32_t pickNumber() override;
  [[nodiscard]] std::uint64_t network() override;
  // How often it started anew.
  [[nodiscard]] int restarts() const;

private:
  struct State;
  explicit Socket(std::unique_ptr<State> state);
  void restartIfSilent();
  std::unique_ptr<State> state_;
};

} // namespace net
