#include "platform.hpp"

#include <net/address.hpp>

#include <algorithm>
#include <cstring>

namespace net {

std::string toString(const Address& address) {
  in6_addr ip;
  std::memcpy(&ip, address.ip.data(), sizeof(ip));
  std::array<char, INET6_ADDRSTRLEN> text{};
  if (IN6_IS_ADDR_V4MAPPED(&ip)) {
    constexpr std::size_t kIpv4At = 12;
    inet_ntop(AF_INET, address.ip.data() + kIpv4At, text.data(),
              static_cast<socklen_t>(text.size()));
    return std::string{text.data()} + ":" + std::to_string(address.port);
  }
  inet_ntop(AF_INET6, &ip, text.data(), static_cast<socklen_t>(text.size()));
  return "[" + std::string{text.data()} + "]:" + std::to_string(address.port);
}

bool isLoopback(const Address& address) {
  in6_addr ip;
  std::memcpy(&ip, address.ip.data(), sizeof(ip));
  constexpr std::size_t kIpv4At = 12;
  constexpr std::byte kIpv4Loopback{127};
  return IN6_IS_ADDR_LOOPBACK(&ip) ||
         (IN6_IS_ADDR_V4MAPPED(&ip) && address.ip[kIpv4At] == kIpv4Loopback);
}

std::vector<Address> lookUp(const std::string& host, const std::uint16_t port) {
  startNetworking();
  addrinfo hints{};
  hints.ai_family = AF_INET6;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_flags = AI_V4MAPPED | AI_ALL;
  addrinfo* found = nullptr;
  std::vector<Address> result;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0) {
    return result;
  }
  for (const auto* at = found; at != nullptr; at = at->ai_next) {
    sockaddr_in6 raw;
    if (at->ai_family != AF_INET6 || at->ai_addrlen < sizeof(raw)) {
      continue;
    }
    std::memcpy(&raw, at->ai_addr, sizeof(raw));
    Address address{.ip = {}, .scope = raw.sin6_scope_id, .port = port};
    std::memcpy(address.ip.data(), &raw.sin6_addr, address.ip.size());
    if (std::ranges::find(result, address) == result.end()) {
      result.push_back(address);
    }
  }
  freeaddrinfo(found);
  return result;
}

} // namespace net
