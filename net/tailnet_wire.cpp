#include "platform.hpp"

#include <net/tailnet_wire.hpp>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>

namespace net {
namespace {

using namespace std::chrono_literals;

constexpr auto kLookAgainAfter = 5s;
constexpr auto kPatience = 2s; // It is on this computer.

// RFC 1928.
constexpr std::byte kVersion{5};
constexpr std::byte kNoPassword{0};
constexpr std::byte kAssociate{3};
constexpr std::byte kSucceeded{0};
constexpr std::byte kIpv4{1};
constexpr std::byte kIpv6{4};
constexpr std::byte kZero{0};
constexpr std::size_t kIpv4Size = 4;
constexpr std::size_t kIpv6Size = 16;
constexpr std::size_t kIpv4At = kIpv6Size - kIpv4Size; // In an IPv6 address that stands for it.
constexpr std::size_t kPortSize = 2;
constexpr std::size_t kBeforeAddress = 4; // Three bytes and the kind of address.

bool isIpv4(const Address& address) {
  in6_addr ip;
  std::memcpy(&ip, address.ip.data(), sizeof(ip));
  return IN6_IS_ADDR_V4MAPPED(&ip);
}

Address onThisComputer(const std::uint16_t port) {
  Address address{.port = port};
  constexpr std::array<std::uint8_t, kIpv6Size> kLocal{0, 0, 0,    0,    0,   0, 0, 0,
                                                       0, 0, 0xFF, 0xFF, 127, 0, 0, 1};
  std::memcpy(address.ip.data(), kLocal.data(), kLocal.size());
  return address;
}

void append(Bytes& bytes, const Address& address) {
  const auto from = address.ip.begin() + (isIpv4(address) ? kIpv4At : 0);
  bytes.push_back(isIpv4(address) ? kIpv4 : kIpv6);
  bytes.insert(bytes.end(), from, address.ip.end());
  bytes.push_back(static_cast<std::byte>(address.port >> 8));
  bytes.push_back(static_cast<std::byte>(address.port & 0xFF));
}

// How many bytes the address has that starts with this one. 0 if it is a name.
std::size_t sizeOf(const std::byte kind) {
  return kind == kIpv4 ? kIpv4Size : kind == kIpv6 ? kIpv6Size : 0;
}

// What append wrote, without the kind.
Address read(const ByteView bytes, const std::size_t size) {
  auto address = size == kIpv4Size ? onThisComputer(0) : Address{};
  std::memcpy(address.ip.data() + (kIpv6Size - size), bytes.data(), size);
  address.port = static_cast<std::uint16_t>(std::to_integer<unsigned>(bytes[size]) << 8 |
                                            std::to_integer<unsigned>(bytes[size + 1]));
  return address;
}

// Closes itself.
class Connection {
public:
  explicit Connection(const std::uint16_t port)
      : descriptor_{::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)} {
    sockaddr_in raw{};
    raw.sin_family = AF_INET;
    raw.sin_port = htons(port);
    raw.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    works_ = descriptor_ != kNoDescriptor &&
             ::connect(descriptor_, reinterpret_cast<const sockaddr*>(&raw), sizeof(raw)) == 0;
  }
  ~Connection() {
    if (descriptor_ != kNoDescriptor) {
      closeDescriptor(descriptor_);
    }
  }
  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  [[nodiscard]] bool works() const { return works_; }

  void write(const std::span<const std::byte> bytes) {
    works_ = works_ && ::send(descriptor_, reinterpret_cast<const char*>(bytes.data()),
                              static_cast<BufferSize>(bytes.size()),
                              0) == static_cast<std::ptrdiff_t>(bytes.size());
  }
  // Zeros if it does not work.
  Bytes read(const std::size_t size) {
    Bytes bytes(size);
    for (std::size_t done = 0; works_ && done < size;) {
      const auto count = isReady(kPatience)
                             ? ::recv(descriptor_, reinterpret_cast<char*>(bytes.data() + done),
                                      static_cast<BufferSize>(size - done), 0)
                             : 0;
      works_ = count > 0;
      done += works_ ? static_cast<std::size_t>(count) : 0;
    }
    return bytes;
  }
  // There is something to read, or it was closed.
  [[nodiscard]] bool isReady(const std::chrono::milliseconds patience) const {
    pollfd waiting{descriptor_, POLLIN, 0};
    return waitFor(&waiting, 1, static_cast<int>(patience.count())) > 0;
  }

private:
  Descriptor descriptor_;
  bool works_{};
};

// Whether this computer has an address in the tailnet, so that it needs no proxy.
bool hasTailnet() {
  const auto descriptor = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (descriptor == kNoDescriptor) {
    return false;
  }
  // Tailscale itself has this one. Connecting sends nothing, but picks our own address.
  sockaddr_in raw{};
  socklen_t size = sizeof(raw);
  raw.sin_family = AF_INET;
  raw.sin_port = htons(TailnetWire::kUsualPort);
  inet_pton(AF_INET, "100.100.100.100", &raw.sin_addr);
  const bool isKnown = ::connect(descriptor, reinterpret_cast<const sockaddr*>(&raw), size) == 0 &&
                       ::getsockname(descriptor, reinterpret_cast<sockaddr*>(&raw), &size) == 0;
  closeDescriptor(descriptor);
  auto own = onThisComputer(0);
  std::memcpy(own.ip.data() + kIpv4At, &raw.sin_addr, kIpv4Size);
  return isKnown && isInTailnet(own);
}

} // namespace

// Asks for a way out and keeps it, on its own thread.
class TailnetWire::Proxy {
public:
  Proxy(const std::uint16_t port, const bool always)
      : port_{port}, always_{always}, thread_{[this] { run(); }} {}
  ~Proxy() {
    {
      const std::scoped_lock lock{mutex_};
      stopping_ = true;
    }
    changed_.notify_one();
    thread_.join();
  }

  // Where packets for the tailnet go, with their real address in front.
  [[nodiscard]] std::optional<Address> relay() const {
    const std::scoped_lock lock{mutex_};
    return relay_;
  }

private:
  void run() {
    std::optional<Connection> connection;
    for (;;) {
      // It works for as long as the connection is there.
      if (connection && connection->isReady(0ms)) {
        connection.reset();
      }
      auto relay = connection ? this->relay() : std::nullopt;
      if (!connection && (always_ || !hasTailnet())) {
        connection.emplace(port_);
        relay = ask(*connection);
        if (!relay) {
          connection.reset();
        }
      }
      std::unique_lock lock{mutex_};
      relay_ = relay;
      if (changed_.wait_for(lock, kLookAgainAfter, [&] { return stopping_; })) {
        return;
      }
    }
  }

  std::optional<Address> ask(Connection& connection) const {
    connection.write(std::array{kVersion, std::byte{1}, kNoPassword});
    if (connection.read(2) != Bytes{kVersion, kNoPassword}) {
      return std::nullopt;
    }
    Bytes request{kVersion, kAssociate, kZero};
    append(request, Address{.ip = onThisComputer(0).ip}); // Any of our ports.
    connection.write(request);
    const auto answer = connection.read(kBeforeAddress);
    const auto size = sizeOf(answer[kBeforeAddress - 1]);
    if (!connection.works() || answer[1] != kSucceeded || size == 0) {
      return std::nullopt;
    }
    const auto where = connection.read(size + kPortSize);
    // It is on this computer, whatever it calls that.
    return connection.works() ? std::optional{onThisComputer(net::read(where, size).port)}
                              : std::nullopt;
  }

  const std::uint16_t port_;
  const bool always_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  bool stopping_{};
  std::optional<Address> relay_;
  std::thread thread_; // Last, because it uses the others.
};

TailnetWire::TailnetWire(std::unique_ptr<Wire> wire, const std::uint16_t proxyPort,
                         const bool always)
    : wire_{std::move(wire)}, proxy_{std::make_unique<Proxy>(proxyPort, always)} {}
TailnetWire::~TailnetWire() = default;

bool TailnetWire::usesProxy() const {
  return proxy_->relay().has_value();
}

void TailnetWire::send(const Address& to, const ByteView packet) {
  const auto relay = isInTailnet(to) ? proxy_->relay() : std::nullopt;
  if (!relay) {
    return wire_->send(to, packet);
  }
  Bytes wrapped{kZero, kZero, kZero}; // The last says that it is not a fragment.
  append(wrapped, to);
  wrapped.insert(wrapped.end(), packet.begin(), packet.end());
  wire_->send(*relay, wrapped);
}

std::optional<Wire::Received> TailnetWire::receive() {
  for (;;) {
    auto received = wire_->receive();
    if (!received || received->from != proxy_->relay()) {
      return received;
    }
    const ByteView packet{received->packet};
    const auto size = packet.size() < kBeforeAddress ? 0 : sizeOf(packet[kBeforeAddress - 1]);
    const auto start = kBeforeAddress + size + kPortSize;
    if (size != 0 && packet.size() >= start) {
      return Received{read(packet.subspan(kBeforeAddress), size),
                      {packet.begin() + static_cast<std::ptrdiff_t>(start), packet.end()}};
    }
  }
}

bool isInTailnet(const Address& address) {
  const auto at = [&](const std::size_t place) {
    return std::to_integer<unsigned>(address.ip[place]);
  };
  if (isIpv4(address)) {
    return at(kIpv4At) == 100 && (at(kIpv4At + 1) & 0xC0) == 64; // 100.64.0.0/10
  }
  constexpr std::array<unsigned, 6> kRange{0xFD, 0x7A, 0x11, 0x5C, 0xA1, 0xE0};
  for (std::size_t place = 0; place < kRange.size(); ++place) {
    if (at(place) != kRange[place]) {
      return false;
    }
  }
  return true;
}

bool isInTailnet(const std::string& host) {
  Address address;
  if (inet_pton(AF_INET6, host.c_str(), address.ip.data()) == 1 ||
      inet_pton(AF_INET6, ("::ffff:" + host).c_str(), address.ip.data()) == 1) {
    return isInTailnet(address);
  }
  return host.ends_with(".ts.net");
}

} // namespace net
