#pragma once

#include <net/wire.hpp>

#include <cstdint>
#include <memory>
#include <optional>

namespace net {

// Sends and receives packets over UDP.
class Socket final : public Wire {
public:
  // Port 0 takes any that is free. Nothing if the port is in use.
  [[nodiscard]] static std::optional<Socket> open(std::uint16_t port);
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

private:
  struct State;
  explicit Socket(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

} // namespace net
