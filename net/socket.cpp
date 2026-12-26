#include "platform.hpp"

#include <net/socket.hpp>

#include <algorithm>
#include <array>
#include <cstring>

namespace net {
namespace {

// Room for a burst while this thread is busy: a tenth of a second at 250 Mbps.
constexpr int kKernelBuffer = 3 << 20;

sockaddr_in6 toRaw(const Address& address) {
  sockaddr_in6 raw{};
  raw.sin6_family = AF_INET6;
  raw.sin6_port = htons(address.port);
  raw.sin6_scope_id = address.scope;
  std::memcpy(&raw.sin6_addr, address.ip.data(), address.ip.size());
  return raw;
}

Address fromRaw(const sockaddr_in6& raw) {
  Address address{.ip = {}, .scope = raw.sin6_scope_id, .port = ntohs(raw.sin6_port)};
  std::memcpy(address.ip.data(), &raw.sin6_addr, address.ip.size());
  return address;
}

template <typename Value>
bool set(const Descriptor descriptor, const int level, const int option, const Value value) {
  return setsockopt(descriptor, level, option, reinterpret_cast<const char*>(&value),
                    sizeof(value)) == 0;
}

// A socket on every address of this computer, or only on the one it uses to
// talk to itself.
Descriptor bound(const std::uint16_t port, const in6_addr& where) {
  const auto descriptor = ::socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
  if (descriptor == kNoDescriptor) {
    return kNoDescriptor;
  }
  sockaddr_in6 raw{};
  raw.sin6_family = AF_INET6;
  raw.sin6_port = htons(port);
  raw.sin6_addr = where;
  if (!set(descriptor, IPPROTO_IPV6, IPV6_V6ONLY, 0) || !setNonBlocking(descriptor) ||
      ::bind(descriptor, reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)) != 0) {
    closeDescriptor(descriptor);
    return kNoDescriptor;
  }
  return descriptor;
}

sockaddr_in6 ownAddress(const Descriptor descriptor) {
  sockaddr_in6 raw{};
  socklen_t size = sizeof(raw);
  getsockname(descriptor, reinterpret_cast<sockaddr*>(&raw), &size);
  return raw;
}

} // namespace

struct Socket::State {
  ~State() {
    for (const auto descriptor : {network, waker}) {
      if (descriptor != kNoDescriptor) {
        closeDescriptor(descriptor);
      }
    }
  }

  Descriptor network{kNoDescriptor};
  // Sends to itself to end a wait. Unlike a pipe, this works on Windows too.
  Descriptor waker{kNoDescriptor};
};

Socket::Socket(std::unique_ptr<State> state) : state_{std::move(state)} {}
Socket::~Socket() = default;
Socket::Socket(Socket&&) noexcept = default;
Socket& Socket::operator=(Socket&&) noexcept = default;

std::optional<Socket> Socket::open(const std::uint16_t port) {
  startNetworking();
  auto state = std::make_unique<State>();
  state->network = bound(port, in6addr_any);
  state->waker = bound(0, in6addr_loopback);
  if (state->network == kNoDescriptor || state->waker == kNoDescriptor) {
    return std::nullopt;
  }
  const auto own = ownAddress(state->waker);
  if (::connect(state->waker, reinterpret_cast<const sockaddr*>(&own), sizeof(own)) != 0) {
    return std::nullopt;
  }
  // It works without these too, only with more losses.
  static_cast<void>(set(state->network, SOL_SOCKET, SO_RCVBUF, kKernelBuffer));
  static_cast<void>(set(state->network, SOL_SOCKET, SO_SNDBUF, kKernelBuffer));
  return Socket{std::move(state)};
}

std::uint16_t Socket::port() const {
  return ntohs(ownAddress(state_->network).sin6_port);
}

void Socket::send(const Address& to, const ByteView packet) {
  const auto raw = toRaw(to);
  static_cast<void>(::sendto(state_->network, reinterpret_cast<const char*>(packet.data()),
                             static_cast<BufferSize>(packet.size()), 0,
                             reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)));
}

std::optional<Socket::Received> Socket::receive() {
  // One byte more than we ever send, to notice packets that are not ours.
  std::array<std::byte, kLargestPacket + 1> buffer;
  for (;;) {
    sockaddr_in6 from{};
    socklen_t fromSize = sizeof(from);
    const auto size = ::recvfrom(state_->network, reinterpret_cast<char*>(buffer.data()),
                                 static_cast<BufferSize>(buffer.size()), 0,
                                 reinterpret_cast<sockaddr*>(&from), &fromSize);
    if (size < 0) {
#ifdef _WIN32
      // Windows reports here that an earlier packet could not be delivered, or
      // that this one is too large. Neither says anything about the next.
      const auto error = WSAGetLastError();
      if (error == WSAECONNRESET || error == WSAEMSGSIZE) {
        continue;
      }
#endif
      return std::nullopt;
    }
    if (static_cast<std::size_t>(size) <= kLargestPacket) {
      return Received{fromRaw(from), {buffer.begin(), buffer.begin() + size}};
    }
  }
}

void Socket::wait(const Time until) {
  using namespace std::chrono_literals;
  // Never early, or the caller would spin until the time has come.
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now());
  const auto milliseconds =
      static_cast<int>(std::clamp<std::chrono::milliseconds>(left, 0ms, 1h).count());
  std::array<pollfd, 2> descriptors{pollfd{state_->network, POLLIN, 0},
                                    pollfd{state_->waker, POLLIN, 0}};
  waitFor(descriptors.data(), static_cast<unsigned>(descriptors.size()), milliseconds);
  if (descriptors[1].revents != 0) {
    std::array<char, 16> ignored;
    while (::recv(state_->waker, ignored.data(), static_cast<BufferSize>(ignored.size()), 0) > 0) {
    }
  }
}

void Socket::wake() {
  constexpr char kAnything = 0;
  static_cast<void>(::send(state_->waker, &kAnything, sizeof(kAnything), 0));
}

} // namespace net
