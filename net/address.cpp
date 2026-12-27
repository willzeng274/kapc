#include "platform.hpp"

#include <net/address.hpp>

#include <algorithm>
#include <charconv>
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

namespace {

unsigned at(const Address& address, const std::size_t place) {
  return std::to_integer<unsigned>(address.ip[place]);
}

bool isIpv4(const Address& address) {
  in6_addr ip;
  std::memcpy(&ip, address.ip.data(), sizeof(ip));
  return IN6_IS_ADDR_V4MAPPED(&ip);
}

} // namespace

bool isPrivate(const Address& address) {
  if (!isIpv4(address)) {
    return (at(address, 0) & 0xFE) == 0xFC || (at(address, 0) == 0xFE && at(address, 1) >= 0x80);
  }
  const auto first = at(address, 12);
  const auto second = at(address, 13);
  return first == 10 || (first == 172 && second >= 16 && second < 32) ||
         (first == 192 && second == 168) || (first == 169 && second == 254);
}

bool isUsable(const Address& address) {
  constexpr unsigned kFirstGroup = 224; // Groups and what is reserved, up to 255.255.255.255.
  const bool isGroup = isIpv4(address) ? at(address, 12) >= kFirstGroup : at(address, 0) == 0xFF;
  const bool isEmpty = isIpv4(address) ? at(address, 12) == 0 : address.ip == Address{}.ip;
  return address.port != 0 && !isGroup && !isEmpty && !isLoopback(address);
}

std::optional<Address> toAddress(const std::string& text) {
  const auto [host, port] = split(text);
  Address address{.port = port.value_or(0)};
  if (!port || (inet_pton(AF_INET6, host.c_str(), address.ip.data()) != 1 &&
                inet_pton(AF_INET6, ("::ffff:" + host).c_str(), address.ip.data()) != 1)) {
    return std::nullopt;
  }
  return address;
}

Place split(const std::string& text) {
  const auto colon = text.rfind(':');
  const bool isWrapped = text.starts_with('[');
  // More than one is an IPv6 address, which needs [] in front of a port.
  if (colon == std::string::npos ||
      (isWrapped ? text[colon - 1] != ']' : text.find(':') != colon)) {
    return {isWrapped && text.ends_with(']') ? text.substr(1, text.size() - 2) : text};
  }
  std::uint16_t port{};
  const auto* const end = text.data() + text.size();
  const auto [last, error] = std::from_chars(text.data() + colon + 1, end, port);
  if (error != std::errc{} || last != end || port == 0) {
    return {text};
  }
  return {isWrapped ? text.substr(1, colon - 2) : text.substr(0, colon), port};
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
