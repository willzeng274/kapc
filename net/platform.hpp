#pragma once

#include <cstddef>

// The same socket functions everywhere.

#ifdef _WIN32
#include <winsock2.h>

#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace net {

#ifdef _WIN32
using Descriptor = SOCKET;
using BufferSize = int;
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
#else
using Descriptor = int;
using BufferSize = std::size_t;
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
#endif

} // namespace net
