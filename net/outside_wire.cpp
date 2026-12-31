#include "platform.hpp"
#include "raw.hpp"

#include <net/outside_wire.hpp>
#include <net/relay_wire.hpp>
#include <net/tailnet_wire.hpp>

#include <plum/plum.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace net {
namespace {

using namespace std::chrono_literals;

// Routers forget a port that is quiet for 30 seconds (RFC 4787).
constexpr auto kAskEvery = 20s;
constexpr auto kRepeatAfter = 500ms; // As RFC 8489 suggests.
constexpr int kMostRepeats = 5;      // Then the server does not answer here.
// A computer that moved to another network should not wait for long.
constexpr auto kLookEvery = 3s;
constexpr auto kLookUpEvery = 10min; // Servers seldom move.

// ---- STUN, RFC 8489 ----

constexpr std::array kRequest{std::byte{0x00}, std::byte{0x01}};
constexpr std::array kSuccess{std::byte{0x01}, std::byte{0x01}};
constexpr std::array kCookie{std::byte{0x21}, std::byte{0x12}, std::byte{0xA4}, std::byte{0x42}};
// After the kind and the length.
constexpr std::size_t kCookieAt = 4;
constexpr std::size_t kNumberAt = 8;
constexpr std::size_t kNumberSize = 12;
constexpr std::size_t kHeaderSize = kNumberAt + kNumberSize;
constexpr unsigned kAddressAttribute = 0x0020; // XOR-MAPPED-ADDRESS
// Kinds of addresses in STUN.
constexpr unsigned kIpv4 = 1;
constexpr unsigned kIpv6 = 2;

using Number = std::array<std::byte, kNumberSize>;

Bytes request(const Number& number) {
  Bytes packet{kRequest.begin(), kRequest.end()};
  packet.resize(kCookieAt); // No attributes, so the length is 0.
  packet.insert(packet.end(), kCookie.begin(), kCookie.end());
  packet.insert(packet.end(), number.begin(), number.end());
  return packet;
}

bool isAnswer(const ByteView packet) {
  return packet.size() >= kHeaderSize &&
         std::ranges::equal(packet.first(kSuccess.size()), kSuccess) &&
         std::ranges::equal(packet.subspan(kCookieAt, kCookie.size()), kCookie);
}

unsigned twoBytes(const ByteView bytes, const std::size_t at) {
  return std::to_integer<unsigned>(bytes[at]) << 8 | std::to_integer<unsigned>(bytes[at + 1]);
}

// The address that the server saw. It is mixed with the cookie and the number, because some
// routers change every address that they find in a packet.
std::optional<Address> addressIn(const ByteView packet) {
  constexpr std::size_t kIpAt = 4; // After its kind and the port.
  for (std::size_t at = kHeaderSize; at + 4 <= packet.size();) {
    const auto size = twoBytes(packet, at + 2);
    const auto value = packet.subspan(at + 4);
    if (size > value.size()) {
      break;
    }
    const auto kind = size > kIpAt ? std::to_integer<unsigned>(value[1]) : 0;
    const auto ipSize = kind == kIpv4 ? kIpv4Size : kind == kIpv6 ? kIpv6Size : 0;
    if (twoBytes(packet, at) == kAddressAttribute && ipSize != 0 && size >= kIpAt + ipSize) {
      Address address{.port =
                          static_cast<std::uint16_t>(twoBytes(value, 2) ^ twoBytes(kCookie, 0))};
      const auto start = kind == kIpv4 ? kIpv4At : 0;
      for (std::size_t each = 0; each < ipSize; ++each) {
        address.ip[start + each] = value[kIpAt + each] ^ packet[kCookieAt + each];
      }
      if (kind == kIpv4) {
        address.ip[kIpv4At - 1] = address.ip[kIpv4At - 2] = std::byte{0xFF};
      }
      return address;
    }
    at += 4 + (size + 3) / 4 * 4; // They are filled up to a multiple of 4.
  }
  return std::nullopt;
}

void addOnce(std::vector<Address>& all, const Address& address) {
  if (isUsable(address) && std::ranges::find(all, address) == all.end()) {
    all.push_back(address);
  }
}

} // namespace

struct OutsideWire::Server {
  Address address;
  Number number{};
  Time askAt{};
  int repeats{};
  std::optional<Address> sees{};
};

// Looks at the networks of this computer and looks up the servers, on its own thread,
// because the second can take long.
class OutsideWire::Scout {
public:
  Scout(std::vector<std::string> names, const std::uint16_t port, std::function<void()> wake)
      : names_{std::move(names)}, port_{port}, wake_{std::move(wake)}, thread_{[this] { run(); }} {}
  ~Scout() {
    {
      const std::scoped_lock lock{mutex_};
      stopping_ = true;
    }
    changed_.notify_one();
    thread_.join();
  }

  // Never waits, although a question to a name server can take long.
  void setLooking(const bool on) {
    {
      const std::scoped_lock lock{mutex_};
      if (std::exchange(isLooking_, on) == on) {
        return;
      }
      own_.clear();
      newServers_.reset();
    }
    changed_.notify_one();
  }

  [[nodiscard]] std::vector<Address> own() const {
    const std::scoped_lock lock{mutex_};
    return own_;
  }
  // Once for each time that something changed.
  [[nodiscard]] std::optional<std::vector<Address>> newServers() {
    const std::scoped_lock lock{mutex_};
    return std::exchange(newServers_, {});
  }

private:
  [[nodiscard]] std::vector<Address> look() const {
    std::vector<Address> result;
    for (const auto& raw : ownAddresses()) {
      auto address = fromRaw(raw);
      address.port = port_;
      // Those of a network interface mean nothing elsewhere, and Tailscale is tried anyway.
      if (address.scope == 0 && !isInTailnet(address)) {
        addOnce(result, address);
      }
    }
    return result;
  }

  void run() {
    startNetworking();
    auto lookUpAt = Clock::now();
    std::unique_lock lock{mutex_};
    while (!stopping_) {
      if (!isLooking_) {
        changed_.wait(lock, [&] { return stopping_ || isLooking_; });
        lookUpAt = Clock::now();
        continue;
      }
      const auto before = own_;
      lock.unlock();
      const auto own = look();
      std::optional<std::vector<Address>> servers;
      // Another network can have other routers, and may have no IPv6.
      if (own != before || Clock::now() >= lookUpAt) {
        servers.emplace();
        for (const auto& name : names_) {
          const auto [host, port] = split(name);
          constexpr std::uint16_t kUsualPort = 3478; // Of STUN.
          for (const auto& address : lookUp(host, port.value_or(kUsualPort))) {
            addOnce(*servers, address);
          }
        }
        // Without an answer there was no network, so it is worth another try soon.
        lookUpAt = Clock::now() + (servers->empty() ? Clock::duration{kLookEvery} : kLookUpEvery);
      }
      lock.lock();
      if (!isLooking_) {
        continue;
      }
      own_ = own;
      if (servers) {
        newServers_ = std::move(servers);
        wake_();
      }
      changed_.wait_for(lock, kLookEvery, [&] { return stopping_ || !isLooking_; });
    }
  }

  const std::vector<std::string> names_;
  const std::uint16_t port_;
  const std::function<void()> wake_;
  mutable std::mutex mutex_; // For everything below but the thread.
  std::condition_variable changed_;
  bool stopping_{};
  bool isLooking_{true};
  std::vector<Address> own_;
  std::optional<std::vector<Address>> newServers_;
  std::thread thread_; // Last, because it uses the others.
};

// A port that the router keeps open for this computer. Closing it waits for the router, so that
// happens on a thread of its own. The library is one for the whole program.
class OutsideWire::RouterPort {
public:
  RouterPort(const std::uint16_t port, std::function<void()> wake)
      : port_{port}, wake_{std::move(wake)}, thread_{[this] { run(); }} {}
  ~RouterPort() {
    {
      const std::scoped_lock lock{mutex_};
      stopping_ = true;
    }
    changed_.notify_one();
    thread_.join();
  }
  RouterPort(const RouterPort&) = delete;
  RouterPort& operator=(const RouterPort&) = delete;

  void setOpen(const bool on) {
    {
      const std::scoped_lock lock{mutex_};
      isWanted_ = on;
      if (!on) {
        address_.reset();
      }
    }
    changed_.notify_one();
  }

  [[nodiscard]] std::optional<Address> address() const {
    const std::scoped_lock lock{mutex_};
    return address_;
  }

private:
  void run() {
    bool isOpen = false;
    std::unique_lock lock{mutex_};
    while (!stopping_ || isOpen) {
      const bool isWanted = isWanted_ && !stopping_;
      if (isWanted == isOpen) {
        changed_.wait(lock);
        continue;
      }
      isOpen = isWanted;
      lock.unlock();
      isWanted ? open() : static_cast<void>(plum_cleanup());
      lock.lock();
    }
  }

  void open() {
    plum_config_t config{};
    config.log_level = PLUM_LOG_LEVEL_NONE;
    if (plum_init(&config) != PLUM_ERR_SUCCESS) {
      return;
    }
    plum_mapping_t mapping{};
    mapping.protocol = PLUM_IP_PROTOCOL_UDP;
    mapping.internal_port = port_;
    mapping.user_ptr = this;
    plum_create_mapping(&mapping,
                        [](int, const plum_state_t state, const plum_mapping_t* const given) {
                          static_cast<RouterPort*>(given->user_ptr)->on(state, *given);
                        });
  }

  void on(const plum_state_t state, const plum_mapping_t& mapping) {
    std::optional<Address> address;
    if (state == PLUM_STATE_SUCCESS) {
      const std::string host{mapping.external_host};
      const bool isIpv6 = host.find(':') != std::string::npos;
      address = toAddress((isIpv6 ? "[" + host + "]" : host) + ":" +
                          std::to_string(mapping.external_port));
    }
    {
      const std::scoped_lock lock{mutex_};
      address_ = isWanted_ ? address : std::nullopt;
    }
    wake_();
  }

  const std::uint16_t port_;
  const std::function<void()> wake_;
  mutable std::mutex mutex_; // For everything below but the thread.
  std::condition_variable changed_;
  bool stopping_{};
  bool isWanted_{true};
  std::optional<Address> address_;
  std::thread thread_; // Last, because it uses the others.
};

std::vector<std::string> OutsideWire::usualServers() {
  return {"stun.cloudflare.com:3478", "stun.l.google.com:19302"};
}

OutsideWire::OutsideWire(std::unique_ptr<Wire> wire, std::vector<std::string> servers,
                         const bool asksRouter)
    : wire_{std::move(wire)}, names_{std::move(servers)}, asksRouter_{asksRouter} {}
OutsideWire::~OutsideWire() = default;

void OutsideWire::setOutside(const Outside outside) {
  if (outside == outside_) {
    return;
  }
  outside_ = outside;
  const bool looks = outside == Outside::look;
  const auto wake = [this] { wire_->wake(); };
  if (scout_) {
    scout_->setLooking(looks);
  } else if (looks) {
    scout_ = std::make_unique<Scout>(names_, port(), wake);
  }
  if (!looks) {
    servers_.clear();
  }
  if (routerPort_ && outside != Outside::keep) {
    routerPort_->setOpen(looks);
  } else if (looks && asksRouter_) {
    routerPort_ = std::make_unique<RouterPort>(port(), wake);
  }
}

std::vector<Address> OutsideWire::outside() {
  if (outside_ != Outside::look) {
    return {};
  }
  auto result = scout_->own();
  if (const auto opened = routerPort_ ? routerPort_->address() : std::nullopt) {
    addOnce(result, *opened);
  }
  for (const auto& server : servers_) {
    if (server.sees) {
      addOnce(result, *server.sees);
    }
  }
  return result;
}

void OutsideWire::ask() {
  if (outside_ != Outside::look) {
    return;
  }
  const auto time = now();
  if (const auto found = scout_->newServers()) {
    servers_.clear();
    for (const auto& address : *found) {
      servers_.push_back({.address = address, .askAt = time});
    }
  }
  for (auto& server : servers_) {
    if (time < server.askAt) {
      continue;
    }
    if (server.repeats == 0) {
      fillRandom(server.number);
    } else if (server.repeats > kMostRepeats) {
      server.sees.reset(); // What it saw before is not true any more.
      server.repeats = 0;
      server.askAt = time + kAskEvery;
      continue;
    }
    ++server.repeats;
    server.askAt = time + kRepeatAfter;
    wire_->send(server.address, request(server.number));
  }
}

bool OutsideWire::takeAnswer(const Received& received) {
  if (servers_.empty() || !isAnswer(received.packet)) {
    return false;
  }
  const auto number = ByteView{received.packet}.subspan(kNumberAt, kNumberSize);
  const auto server = std::ranges::find_if(servers_, [&](const auto& each) {
    return each.repeats > 0 && each.address == received.from &&
           std::ranges::equal(each.number, number);
  });
  if (server == servers_.end()) {
    return false;
  }
  server->sees = addressIn(received.packet);
  server->repeats = 0;
  server->askAt = now() + kAskEvery;
  return true;
}

std::optional<Wire::Received> OutsideWire::receive() {
  for (;;) {
    auto received = wire_->receive();
    if (!received || !takeAnswer(*received)) {
      return received;
    }
  }
}

bool OutsideWire::wait(const Time until) {
  ask();
  auto next = until;
  for (const auto& server : servers_) {
    next = std::min(next, server.askAt);
  }
  return wire_->wait(next);
}

void OutsideWire::wake() {
  wire_->wake();
}

} // namespace net
