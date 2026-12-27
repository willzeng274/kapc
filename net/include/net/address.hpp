#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace net {

// Where packets go: an IPv6 address and a port. IPv4 addresses are written as
// IPv6 ones (RFC 4291, 2.5.5.2), so that one socket is enough for both.
struct Address {
  std::array<std::byte, 16> ip{};
  std::uint32_t scope{}; // The network interface, for an address that needs one.
  std::uint16_t port{};

  bool operator==(const Address&) const = default;
};

[[nodiscard]] std::string toString(const Address& address);
// Whether it is the address of a computer for itself.
[[nodiscard]] bool isLoopback(const Address& address);
// Whether it only means something on one network, such as 192.168.1.7 (RFC 1918, 3927, 4193
// and 4291).
[[nodiscard]] bool isPrivate(const Address& address);
// Whether a packet to it can reach a single computer.
[[nodiscard]] bool isUsable(const Address& address);

// What people write, like mini.local, mini.local:5000, 10.0.0.7:5000 or [fd7a::1]:5000.
struct Place {
  std::string host;
  std::optional<std::uint16_t> port{}; // Nothing if it is not there.
};
[[nodiscard]] Place split(const std::string& text);

// What toString wrote. Never looks anything up.
[[nodiscard]] std::optional<Address> toAddress(const std::string& text);

// Every address of a host, which may be a name or an address. This can take
// seconds.
[[nodiscard]] std::vector<Address> lookUp(const std::string& host, std::uint16_t port);

} // namespace net
