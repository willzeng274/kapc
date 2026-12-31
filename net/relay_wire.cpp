#include "tunnel.hpp"

#include <net/relay_wire.hpp>
#include <net/tailnet_wire.hpp>

#include <journal/journal.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <string_view>
#include <utility>

namespace net {
namespace {

using namespace std::chrono_literals;

constexpr std::size_t kAddressSize = sizeof(Address::ip);
constexpr std::array kPrefix{std::byte{0xFD}, std::byte{'k'}, std::byte{'a'}, std::byte{'p'}};
// A relay has no ports, but an address needs one.
constexpr std::uint16_t kPort = 1;
constexpr std::size_t kMostArrived = 1024; // Nobody took them for long, and memory is not endless.

// A way that is not clearly faster is no shorter one, for example a VPN that has a relay itself.
constexpr int kFaster = 2;
// One bad moment of the Wi-Fi says little, so it is tried again, but less and less often.
constexpr auto kTryNearerAtFirst = 30s;
constexpr auto kTryNearerAtLeastEvery = 10min;
// The same for a lost connection to the relay. Someone who uses it does not wait for long.
constexpr auto kTryAgainAtFirst = 1s;
constexpr auto kTryAgainAtLeastEvery = 30s;
constexpr auto kTryAgainWhileUsed = 5s;
// Longer than a computer waits before it calls another one again.
constexpr auto kUnusedFor = 5min;

Address toAddress(const ByteView bytes) {
  Address address{.port = kPort};
  std::copy_n(bytes.begin(), kAddressSize, address.ip.begin());
  return address;
}

// Only in the network of this computer, because a relay could name anything.
bool isNearby(const std::string& url) {
  constexpr std::string_view kScheme = "http://";
  if (!url.starts_with(kScheme)) {
    return false;
  }
  const auto host = url.substr(kScheme.size(), url.find('/', kScheme.size()) - kScheme.size());
  const auto address = net::toAddress(host);
  return address && (isPrivate(*address) || isInTailnet(*address));
}

// The shorter way to the relay.
enum class Nearer : std::uint8_t { none, open, works, failed, used };

} // namespace

// Filled by the threads of the tunnels.
struct RelayWire::Arrivals {
  mutable std::mutex mutex; // For the next five.
  std::deque<Received> packets;
  std::optional<Address> own;
  std::optional<Problem> problem;
  std::string near; // Empty if the relay did not say one.
  Nearer nearer{};
  Clock::duration usualTook{}; // Until it was open.
  std::atomic<bool> isClosed{};
  std::atomic<bool> isAsked{}; // By wake, and not by a packet.
};

RelayWire::RelayWire(std::unique_ptr<Wire> wire, Relay relay)
    : wire_{std::move(wire)}, relay_{std::move(relay)}, arrivals_{std::make_unique<Arrivals>()},
      tryAgainAfter_{kTryAgainAtFirst} {
  look();
}

RelayWire::~RelayWire() = default;

std::optional<Address> RelayWire::address() const {
  const std::scoped_lock lock{arrivals_->mutex};
  return arrivals_->own;
}

std::optional<RelayWire::Problem> RelayWire::problem() const {
  const std::scoped_lock lock{arrivals_->mutex};
  return arrivals_->problem;
}

// The events come on the thread of the tunnel.
std::unique_ptr<Tunnel> RelayWire::open(const std::string& near) {
  const bool isNear = !near.empty();
  const auto onMessage = [this, isNear, isFirst = true](Bytes message) mutable {
    if (message.size() < kAddressSize) {
      return;
    }
    const auto address = toAddress(message);
    {
      auto& arrivals = *arrivals_;
      const std::scoped_lock lock{arrivals.mutex};
      if (std::exchange(isFirst, false)) { // The answer to the secret.
        if (isNear) {
          arrivals.nearer = arrivals.own == address ? Nearer::works : Nearer::failed;
        } else {
          arrivals.own = address;
          arrivals.problem.reset();
          journal::write("relay_connected", {});
        }
      } else if (arrivals.packets.size() < kMostArrived) {
        message.erase(message.begin(), message.begin() + kAddressSize);
        arrivals.packets.push_back({address, std::move(message)});
      }
    }
    wire_->wake();
  };
  const auto onClosed = [this, isNear](const TunnelEnd end) {
    {
      auto& arrivals = *arrivals_;
      const std::scoped_lock lock{arrivals.mutex};
      if (isNear && arrivals.nearer != Nearer::used) {
        arrivals.nearer = Nearer::failed;
      } else if (isNear || arrivals.nearer != Nearer::used) { // Otherwise it was replaced.
        arrivals.own.reset();
        arrivals.isClosed = true;
        constexpr std::array<std::string_view, 4> kNames{"lost", "unreachable", "crowded", "full"};
        const auto next = end == TunnelEnd::crowded ? Problem::crowded
                          : end == TunnelEnd::full  ? Problem::full
                                                    : Problem::unreachable;
        // Otherwise the journal would grow with every try.
        if (std::exchange(arrivals.problem, next) != next || end == TunnelEnd::lost) {
          journal::write("relay_closed", {{"why", kNames.at(static_cast<std::size_t>(end))}});
        }
      }
    }
    wire_->wake();
  };
  const auto onNear = [this](std::string address) {
    const std::scoped_lock lock{arrivals_->mutex};
    arrivals_->near = std::move(address);
  };
  // The relay sends everything to the newest that told the secret, so decide before that.
  const auto onOpen = [this, isNear, since = Clock::now()] {
    const auto took = Clock::now() - since;
    {
      const std::scoped_lock lock{arrivals_->mutex};
      if (isNear) {
        const bool isFaster = took * kFaster < arrivals_->usualTook;
        arrivals_->nearer = isFaster ? Nearer::open : Nearer::failed;
        journal::write(
            "relay_nearby",
            {{"is_faster", isFaster}, {"opened_ms", took}, {"usual_ms", arrivals_->usualTook}});
      } else {
        arrivals_->usualTook = took;
      }
    }
    wire_->wake();
  };
  auto tunnel = openTunnel(relay_.url,
                           {.onMessage = onMessage,
                            .onClosed = onClosed,
                            .onNear = isNear ? std::function<void(std::string)>{} : onNear,
                            .onOpen = onOpen},
                           near);
  if (!isNear) {
    tunnel->send({relay_.secret.begin(), relay_.secret.end()});
  }
  return tunnel;
}

void RelayWire::connect() {
  connectedAt_ = now();
  nearer_.reset();
  {
    const std::scoped_lock lock{arrivals_->mutex};
    arrivals_->isClosed = false;
    arrivals_->near.clear();
    arrivals_->nearer = Nearer::none;
  }
  tryNearerAt_ = {};
  tryNearerAfter_ = kTryNearerAtFirst;
  tunnel_ = open({});
}

void RelayWire::comeNearer() {
  std::string near;
  auto state = Nearer::none;
  {
    const std::scoped_lock lock{arrivals_->mutex};
    state = arrivals_->nearer;
    if (state == Nearer::works) {
      arrivals_->nearer = Nearer::used;
    } else if (state == Nearer::open) {
      arrivals_->nearer = Nearer::none; // Until the answer.
    } else if (state == Nearer::failed) {
      arrivals_->nearer = Nearer::none;
      tryNearerAt_ = now() + tryNearerAfter_;
      tryNearerAfter_ = std::min<Clock::duration>(tryNearerAfter_ * 2, kTryNearerAtLeastEvery);
    }
    const bool isUsed = arrivals_->nearer == Nearer::used;
    if (arrivals_->own && !isUsed && now() >= tryNearerAt_) {
      near = arrivals_->near;
    }
  }
  if (state == Nearer::open && nearer_) {
    nearer_->send({relay_.secret.begin(), relay_.secret.end()});
  }
  if (state == Nearer::works) {
    std::swap(tunnel_, nearer_);
    journal::write("relay_nearer", {});
  }
  if (state == Nearer::works || state == Nearer::failed) {
    nearer_.reset();
  }
  if (tunnel_ && !nearer_ && isNearby(near)) {
    nearer_ = open(near);
  }
}

// Connects again after the connection was lost, and ends one that nobody needs.
void RelayWire::look() {
  const auto time = now();
  if (const auto network = wire_->network(); std::exchange(network_, network) != network) {
    // Whatever was in the way before may not be there.
    tryAgainAt_ = {};
    tryAgainAfter_ = kTryAgainAtFirst;
  }
  if (tunnel_ && arrivals_->isClosed) {
    tunnel_.reset();
    if (time - connectedAt_ > kTryAgainAtLeastEvery) { // It did work.
      tryAgainAfter_ = kTryAgainAtFirst;
    }
    tryAgainAt_ = time + tryAgainAfter_;
    const bool isUsed = usedAt_ != Time{} && time - usedAt_ < kTryAgainAtLeastEvery;
    tryAgainAfter_ = std::min<Clock::duration>(tryAgainAfter_ * 2,
                                               isUsed ? kTryAgainWhileUsed : kTryAgainAtLeastEvery);
  }
  comeNearer();
  const bool isNeeded = isCalled_ || (usedAt_ != Time{} && time - usedAt_ < kUnusedFor);
  if (!isNeeded) {
    nearer_.reset();
    tunnel_.reset();
    const std::scoped_lock lock{arrivals_->mutex};
    arrivals_->own.reset();
  } else if (!tunnel_ && time >= tryAgainAt_) {
    connect();
  }
}

void RelayWire::meetAt(const std::string& url) {
  if (url == relay_.url) {
    return;
  }
  relay_.url = url;
  nearer_.reset();
  tunnel_.reset();
  {
    const std::scoped_lock lock{arrivals_->mutex};
    arrivals_->own.reset();
    arrivals_->problem.reset();
  }
  tryAgainAt_ = {};
  tryAgainAfter_ = kTryAgainAtFirst;
}

void RelayWire::send(const Address& to, const ByteView packet) {
  if (!isAtRelay(to)) {
    return wire_->send(to, packet);
  }
  usedAt_ = now();
  look();
  if (tunnel_) {
    Bytes message{to.ip.begin(), to.ip.end()};
    message.insert(message.end(), packet.begin(), packet.end());
    tunnel_->send(std::move(message));
  }
}

std::optional<Wire::Received> RelayWire::receive() {
  {
    const std::scoped_lock lock{arrivals_->mutex};
    if (!arrivals_->packets.empty()) {
      auto first = std::move(arrivals_->packets.front());
      arrivals_->packets.pop_front();
      usedAt_ = now();
      tryAgainAfter_ = kTryAgainAtFirst;
      return first;
    }
  }
  auto received = wire_->receive();
  // Nobody on a real network has such an address.
  return received && isAtRelay(received->from) ? receive() : std::move(received);
}

bool RelayWire::wait(const Time until) {
  look();
  {
    const std::scoped_lock lock{arrivals_->mutex};
    if (!arrivals_->packets.empty()) {
      return false;
    }
  }
  const bool isComingBack = isCalled_ && !tunnel_;
  wire_->wait(isComingBack ? std::min(until, tryAgainAt_) : until);
  return arrivals_->isAsked.exchange(false);
}

void RelayWire::wake() {
  arrivals_->isAsked = true;
  wire_->wake();
}

bool isAtRelay(const Address& address) {
  return std::equal(kPrefix.begin(), kPrefix.end(), address.ip.begin());
}

} // namespace net
