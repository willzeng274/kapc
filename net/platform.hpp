#pragma once

#include <cstddef>
#include <cstring>
#include <vector>

// The same socket functions everywhere.

#ifdef _WIN32
#include <winsock2.h>

#include <iphlpapi.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace net {

#ifdef _WIN32
using Descriptor = SOCKET;
using BufferSize = int;
inline constexpr int kAlreadyUsed = WSAEADDRINUSE;
inline constexpr int kWouldBlock = WSAEWOULDBLOCK;
inline int lastError() {
  return WSAGetLastError();
}
inline const Descriptor kNoDescriptor = INVALID_SOCKET;
inline void closeDescriptor(const Descriptor descriptor) {
  closesocket(descriptor);
}
inline int waitFor(pollfd* const descriptors, const unsigned count, const int milliseconds) {
  return WSAPoll(descriptors, count, milliseconds);
}
inline bool setNonBlocking(const Descriptor descriptor) {
  u_long on = 1;
  return ioctlsocket(descriptor, static_cast<long>(FIONBIO), &on) == 0;
}
// Windows needs this once before anything else.
inline void startNetworking() {
  static const int started = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data);
  }();
  static_cast<void>(started);
}
// The number of every network this computer is on.
inline std::vector<unsigned> networks() {
  constexpr ULONG kSkip =
      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG size = 0;
  GetAdaptersAddresses(AF_INET6, kSkip, nullptr, nullptr, &size);
  std::vector<std::byte> memory(size);
  auto* const all = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(memory.data());
  std::vector<unsigned> result;
  if (GetAdaptersAddresses(AF_INET6, kSkip, nullptr, all, &size) == NO_ERROR) {
    for (const auto* at = all; at != nullptr; at = at->Next) {
      result.push_back(at->Ipv6IfIndex);
    }
  }
  return result;
}
// Every address of this computer, IPv4 and IPv6.
inline std::vector<sockaddr_storage> ownAddresses() {
  constexpr ULONG kSkip =
      GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  ULONG size = 0;
  GetAdaptersAddresses(AF_UNSPEC, kSkip, nullptr, nullptr, &size);
  std::vector<std::byte> memory(size);
  auto* const all = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(memory.data());
  std::vector<sockaddr_storage> result;
  if (GetAdaptersAddresses(AF_UNSPEC, kSkip, nullptr, all, &size) == NO_ERROR) {
    for (const auto* at = all; at != nullptr; at = at->Next) {
      for (const auto* each = at->FirstUnicastAddress; at->OperStatus == IfOperStatusUp && each;
           each = each->Next) {
        std::memcpy(&result.emplace_back(), each->Address.lpSockaddr,
                    static_cast<std::size_t>(each->Address.iSockaddrLength));
      }
    }
  }
  return result;
}
#else
using Descriptor = int;
using BufferSize = std::size_t;
inline constexpr int kAlreadyUsed = EADDRINUSE;
inline constexpr int kWouldBlock = EAGAIN;
inline int lastError() {
  return errno;
}
inline constexpr Descriptor kNoDescriptor = -1;
inline void closeDescriptor(const Descriptor descriptor) {
  ::close(descriptor);
}
inline int waitFor(pollfd* const descriptors, const unsigned count, const int milliseconds) {
  return ::poll(descriptors, count, milliseconds);
}
inline bool setNonBlocking(const Descriptor descriptor) {
  return ::fcntl(descriptor, F_SETFL, ::fcntl(descriptor, F_GETFL) | O_NONBLOCK) == 0;
}
inline void startNetworking() {}
inline std::vector<unsigned> networks() {
  std::vector<unsigned> result;
  if (auto* const all = if_nameindex()) {
    for (const auto* at = all; at->if_index != 0; ++at) {
      result.push_back(at->if_index);
    }
    if_freenameindex(all);
  }
  return result;
}
// Every address of this computer, IPv4 and IPv6.
inline std::vector<sockaddr_storage> ownAddresses() {
  std::vector<sockaddr_storage> result;
  ifaddrs* all = nullptr;
  if (getifaddrs(&all) == 0) {
    for (const auto* at = all; at != nullptr; at = at->ifa_next) {
      const auto family = at->ifa_addr == nullptr ? AF_UNSPEC : at->ifa_addr->sa_family;
      if ((at->ifa_flags & IFF_UP) != 0 && (family == AF_INET || family == AF_INET6)) {
        std::memcpy(&result.emplace_back(), at->ifa_addr,
                    family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6));
      }
    }
    freeifaddrs(all);
  }
  return result;
}
#endif

} // namespace net
