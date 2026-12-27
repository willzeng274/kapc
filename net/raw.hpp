#pragma once

#include "platform.hpp"

#include <net/address.hpp>

#include <cstring>

// Addresses as the socket functions write them.

namespace net {

inline Address fromRaw(const sockaddr_in6& raw) {
  Address address{.ip = {}, .scope = raw.sin6_scope_id, .port = ntohs(raw.sin6_port)};
  std::memcpy(address.ip.data(), &raw.sin6_addr, address.ip.size());
  return address;
}

inline Address fromRaw(const sockaddr_storage& raw) {
  if (raw.ss_family == AF_INET6) {
    return fromRaw(reinterpret_cast<const sockaddr_in6&>(raw));
  }
  // As IPv6 writes an IPv4 address.
  const auto& ipv4 = reinterpret_cast<const sockaddr_in&>(raw);
  Address address{.port = ntohs(ipv4.sin_port)};
  constexpr std::size_t kIpv4At = 12;
  address.ip[kIpv4At - 1] = address.ip[kIpv4At - 2] = std::byte{0xFF};
  std::memcpy(address.ip.data() + kIpv4At, &ipv4.sin_addr, sizeof(ipv4.sin_addr));
  return address;
}

} // namespace net
