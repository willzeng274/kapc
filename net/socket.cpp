#include "platform.hpp"
#include "raw.hpp"
#include "stuck.hpp"

#include <net/socket.hpp>

#include <journal/journal.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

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

// Only on the same network (scope 2), and not a registered group (flag 1), see
// RFC 4291, 2.7. The rest spells kapc.
constexpr std::array<std::uint8_t, 16> kGroup{0xFF, 0x12, 0, 0, 0,   0,   0,   0,
                                              0,    0,    0, 0, 'k', 'a', 'p', 'c'};

template <typename Value>
bool set(const Descriptor descriptor, const int level, const int option, const Value value) {
  return setsockopt(descriptor, level, option, reinterpret_cast<const char*>(&value),
                    sizeof(value)) == 0;
}

// Has a certain port on every address although someone else has it on a single one.
void allowNarrower([[maybe_unused]] const Descriptor descriptor,
                   [[maybe_unused]] const std::uint16_t port) {
#ifdef __APPLE__ // Elsewhere this would allow the same address twice.
  static_cast<void>(port != 0 && set(descriptor, SOL_SOCKET, SO_REUSEADDR, 1));
#endif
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
  allowNarrower(descriptor, port);
  if (!set(descriptor, IPPROTO_IPV6, IPV6_V6ONLY, 0) || !setNonBlocking(descriptor) ||
      ::bind(descriptor, reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)) != 0) {
    closeDescriptor(descriptor);
    return kNoDescriptor;
  }
  return descriptor;
}

// An IPv4 socket on the address that this computer uses to talk to itself.
Descriptor boundToItself(const std::uint16_t port) {
  const auto descriptor = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (descriptor == kNoDescriptor) {
    return kNoDescriptor;
  }
  sockaddr_in raw{};
  raw.sin_family = AF_INET;
  raw.sin_port = htons(port);
  raw.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  allowNarrower(descriptor, port);
  if (!setNonBlocking(descriptor) ||
      ::bind(descriptor, reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)) != 0) {
    closeDescriptor(descriptor);
    return kNoDescriptor;
  }
  return descriptor;
}

// macOS lets us have a port that another program uses for IPv4, and that program
// then gets our packets. Returns one that is free, which is the given one unless
// that is 0. Returns 0 if it is not. Someone may have it only on the address with which
// this computer talks to itself, as Tailscale does without an interface of its own.
std::uint16_t freeForIpv4(const std::uint16_t port) {
  const auto descriptor = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (descriptor == kNoDescriptor) {
    return port; // No IPv4, so nobody uses it.
  }
  sockaddr_in raw{};
  socklen_t size = sizeof(raw);
  raw.sin_family = AF_INET;
  raw.sin_port = htons(port);
  allowNarrower(descriptor, port);
  const bool isFree = ::bind(descriptor, reinterpret_cast<const sockaddr*>(&raw), size) == 0 &&
                      ::getsockname(descriptor, reinterpret_cast<sockaddr*>(&raw), &size) == 0;
  closeDescriptor(descriptor);
  return isFree ? ntohs(raw.sin_port) : std::uint16_t{0};
}

sockaddr_in6 ownAddress(const Descriptor descriptor) {
  sockaddr_in6 raw{};
  socklen_t size = sizeof(raw);
  getsockname(descriptor, reinterpret_cast<sockaddr*>(&raw), &size);
  return raw;
}

// Receives what is sent to the group on this network. Networks come and go, so
// this is repeated, and being in it already is fine.
bool joinGroup(const Descriptor descriptor, const unsigned network) {
  ipv6_mreq group{};
  std::memcpy(&group.ipv6mr_multiaddr, kGroup.data(), kGroup.size());
  group.ipv6mr_interface = network;
  return set(descriptor, IPPROTO_IPV6, IPV6_JOIN_GROUP, group) || lastError() == kAlreadyUsed;
}

bool sendFrom(const Descriptor descriptor, const Address& to, const ByteView packet) {
  const auto raw = toRaw(to);
  return ::sendto(descriptor, reinterpret_cast<const char*>(packet.data()),
                  static_cast<BufferSize>(packet.size()), 0,
                  reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)) >= 0;
}

std::optional<Wire::Received> receiveFrom(const Descriptor descriptor) {
  // One byte more than we ever send, to notice packets that are not ours.
  constexpr auto kLargest = kLargestPacket + kMostInFront;
  std::array<std::byte, kLargest + 1> buffer;
  for (;;) {
    sockaddr_storage from{};
    socklen_t fromSize = sizeof(from);
    const auto size = ::recvfrom(descriptor, reinterpret_cast<char*>(buffer.data()),
                                 static_cast<BufferSize>(buffer.size()), 0,
                                 reinterpret_cast<sockaddr*>(&from), &fromSize);
    if (size < 0) {
#ifdef _WIN32
      // Windows reports here that an earlier packet could not be delivered, or
      // that this one is too large. Neither says anything about the next.
      const auto error = lastError();
      if (error == WSAECONNRESET || error == WSAEMSGSIZE) {
        continue;
      }
#endif
      return std::nullopt;
    }
    if (static_cast<std::size_t>(size) <= kLargest) {
      return Wire::Received{fromRaw(from), {buffer.begin(), buffer.begin() + size}};
    }
  }
}

} // namespace

struct Socket::State {
  ~State() {
    closeNetwork();
    if (waker != kNoDescriptor) {
      closeDescriptor(waker);
    }
  }
  void closeNetwork() {
    for (auto* const descriptor : {&network, &local}) {
      if (*descriptor != kNoDescriptor) {
        closeDescriptor(std::exchange(*descriptor, kNoDescriptor));
      }
    }
  }
  // False if the port is in use.
  bool openNetwork(const std::uint16_t wanted) {
    network = bound(wanted, in6addr_any);
    if (network == kNoDescriptor) {
      return false;
    }
    port = ntohs(ownAddress(network).sin6_port);
    local = boundToItself(port);
    // It works without these too, only with more losses.
    static_cast<void>(set(network, SOL_SOCKET, SO_RCVBUF, kKernelBuffer));
    static_cast<void>(set(network, SOL_SOCKET, SO_SNDBUF, kKernelBuffer));
    for (const auto each : networks()) {
      static_cast<void>(joinGroup(network, each));
    }
    return true;
  }

  Descriptor network{kNoDescriptor};
  // What this computer sends to itself over IPv4. Otherwise another program could take
  // that, and Tailscale would. Nothing if one already has.
  Descriptor local{kNoDescriptor};
  // Sends to itself to end a wait. Unlike a pipe, this works on Windows too.
  Descriptor waker{kNoDescriptor};

  std::uint16_t port{};
  std::chrono::milliseconds patience{};
  Clock::duration wait{};             // Longer each time that it did not help.
  std::optional<Time> unheardSince{}; // The first packet that was sent since the last arrived.
  Stuck stuck;
  int restarts{};

  // What this computer says to itself, also with a packet to everyone, always arrives. So it says
  // nothing about whether the way to others works.
  bool isOwn(const Address& address) {
    look();
    return isLoopback(address) || std::ranges::find(own, address.ip) != own.end();
  }
  // Counts how often the addresses of this computer changed.
  std::uint64_t changesOfNetwork() {
    look();
    return changes;
  }

private:
  void look() {
    // Asking for all addresses is not free, and a new network takes seconds to be of use.
    constexpr auto kLookEvery = std::chrono::seconds{1};
    const auto time = Clock::now();
    if (time < lookAgainAt) {
      return;
    }
    lookAgainAt = time + kLookEvery;
    std::vector<decltype(Address::ip)> now;
    std::ranges::transform(ownAddresses(), std::back_inserter(now),
                           [](const auto& raw) { return fromRaw(raw).ip; });
    std::ranges::sort(now); // Systems do not always say them in the same order.
    if (std::exchange(own, now) != now) {
      ++changes;
    }
  }

  std::vector<decltype(Address::ip)> own;
  std::uint64_t changes{};
  Time lookAgainAt{};
};

Socket::Socket(std::unique_ptr<State> state) : state_{std::move(state)} {}
Socket::~Socket() = default;
Socket::Socket(Socket&&) noexcept = default;
Socket& Socket::operator=(Socket&&) noexcept = default;

std::optional<Socket> Socket::open(const std::uint16_t port,
                                   const std::chrono::milliseconds patience) {
  startNetworking();
  auto state = std::make_unique<State>();
  state->patience = patience;
  state->wait = patience;
  // One that is free for IPv4 may not be for IPv6. Then any other will do.
  constexpr int kTries = 10;
  bool isOpen = false;
  for (int attempt = 0; !isOpen && attempt < (port == 0 ? kTries : 1); ++attempt) {
    const auto wanted = freeForIpv4(port);
    isOpen = wanted != 0 && state->openNetwork(wanted);
  }
  state->waker = bound(0, in6addr_loopback);
  if (!isOpen || state->waker == kNoDescriptor) {
    return std::nullopt;
  }
  const auto own = ownAddress(state->waker);
  if (::connect(state->waker, reinterpret_cast<const sockaddr*>(&own), sizeof(own)) != 0) {
    return std::nullopt;
  }
  return Socket{std::move(state)};
}

int Socket::restarts() const {
  return state_->restarts;
}

void Socket::restartIfSilent() {
  auto& state = *state_;
  const bool isStuck = state.stuck.is(now());
  if (!isStuck && (!state.unheardSince || now() - *state.unheardSince < state.wait)) {
    return;
  }
  // It has not helped many times by then. The other computer is probably just off.
  constexpr auto kLongestWait = std::chrono::minutes{5};
  state.closeNetwork();
  if (!state.openNetwork(state.port)) {
    return; // Another program was faster. It is tried again with the next wait.
  }
  ++state.restarts;
  journal::write("socket_restarted", {{"could_not_send", isStuck},
                                      {"after_ms", now() - state.unheardSince.value_or(now())}});
  state.stuck.sent();
  state.unheardSince.reset();
  state.wait = std::min<Clock::duration>(state.wait * 2, kLongestWait);
}

std::uint16_t Socket::port() const {
  return state_->port;
}

void Socket::send(const Address& to, const ByteView packet) {
  const bool isOwn = state_->isOwn(to);
  if (!state_->unheardSince && !isOwn) {
    state_->unheardSince = now();
  }
  if (sendFrom(state_->network, to, packet)) {
    if (!isOwn) {
      state_->stuck.sent();
    }
  } else if (lastError() == kWouldBlock) {
    state_->stuck.hadNoRoom(now());
  }
}

bool Socket::sendToAll(const std::uint16_t port, const ByteView packet) {
  Address group{.port = port};
  std::memcpy(group.ip.data(), kGroup.data(), kGroup.size());
  bool possible = false;
  for (const auto network : networks()) {
    group.scope = network;
    if (joinGroup(state_->network, network) &&
        set(state_->network, IPPROTO_IPV6, IPV6_MULTICAST_IF, network)) {
      possible |= sendFrom(state_->network, group, packet);
    }
  }
  return possible;
}

std::optional<Socket::Received> Socket::receive() {
  auto received = receiveFrom(state_->network);
  if (received && state_->unheardSince && !state_->isOwn(received->from)) {
    state_->unheardSince.reset();
    state_->wait = state_->patience;
  }
  return received || state_->local == kNoDescriptor ? std::move(received)
                                                    : receiveFrom(state_->local);
}

bool Socket::wait(const Time until) {
  using namespace std::chrono_literals;
  restartIfSilent();
  // Never early, or the caller would spin until the time has come.
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now());
  const auto milliseconds =
      // For one that waits for nothing. The number for the system is smaller than what times can
      // be.
      static_cast<int>(std::clamp<std::chrono::milliseconds>(left, 0ms, 1h).count());
  std::array descriptors{pollfd{state_->network, POLLIN, 0}, pollfd{state_->waker, POLLIN, 0},
                         pollfd{state_->local, POLLIN, 0}};
  waitFor(descriptors.data(), state_->local == kNoDescriptor ? 2U : 3U, milliseconds);
  if (descriptors[1].revents == 0) {
    return false;
  }
  std::array<char, 16> ignored;
  while (::recv(state_->waker, ignored.data(), static_cast<BufferSize>(ignored.size()), 0) > 0) {
  }
  return true;
}

void Socket::wake() {
  constexpr char kAnything = 0;
  static_cast<void>(::send(state_->waker, &kAnything, sizeof(kAnything), 0));
}

std::uint64_t Socket::network() {
  return state_->changesOfNetwork();
}

std::uint32_t Socket::pickNumber() {
  std::uint32_t number;
  fillRandom(std::as_writable_bytes(std::span{&number, 1}));
  return number;
}

} // namespace net
