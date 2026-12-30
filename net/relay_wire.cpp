#include "tunnel.hpp"

#include <net/relay_wire.hpp>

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
constexpr std::size_t kMostArrived = 1024;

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

} // namespace

// Filled by the thread of the tunnel.
struct RelayWire::Arrivals {
  mutable std::mutex mutex; // For the next three.
  std::deque<Received> packets;
  std::optional<Address> own;
  std::optional<Problem> problem;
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

// On the thread of the tunnel.
void RelayWire::onClosed(const TunnelEnd end) {
  constexpr std::array<std::string_view, 4> kNames{"lost", "unreachable", "crowded", "full"};
  const auto next = end == TunnelEnd::crowded ? Problem::crowded
                    : end == TunnelEnd::full  ? Problem::full
                                              : Problem::unreachable;
  {
    const std::scoped_lock lock{arrivals_->mutex};
    arrivals_->own.reset();
    // Otherwise the journal would grow with every try.
    if (std::exchange(arrivals_->problem, next) != next || end == TunnelEnd::lost) {
      journal::write("relay_closed", {{"why", kNames.at(static_cast<std::size_t>(end))}});
    }
  }
  arrivals_->isClosed = true;
  wire_->wake();
}

void RelayWire::connect() {
  connectedAt_ = now();
  arrivals_->isClosed = false;
  tunnel_ = openTunnel(relay_.url,
                       {.onMessage =
                            [this, &arrivals = *arrivals_](Bytes message) {
                              if (message.size() < kAddressSize) {
                                return;
                              }
                              const auto address = toAddress(message);
                              {
                                const std::scoped_lock lock{arrivals.mutex};
                                if (!arrivals.own) {
                                  arrivals.own = address; // The first answer.
                                  arrivals.problem.reset();
                                  journal::write("relay_connected", {});
                                } else if (arrivals.packets.size() < kMostArrived) {
                                  message.erase(message.begin(), message.begin() + kAddressSize);
                                  arrivals.packets.push_back({address, std::move(message)});
                                }
                              }
                              wire_->wake();
                            },
                        .onClosed = [this](const TunnelEnd end) { onClosed(end); }});
  tunnel_->send({relay_.secret.begin(), relay_.secret.end()});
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
  const bool isNeeded = isCalled_ || (usedAt_ != Time{} && time - usedAt_ < kUnusedFor);
  if (!isNeeded) {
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
