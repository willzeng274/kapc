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

// Every address of a host, which may be a name or an address. This can take
// seconds.
[[nodiscard]] std::vector<Address> lookUp(const std::string& host, std::uint16_t port);

} // namespace net
