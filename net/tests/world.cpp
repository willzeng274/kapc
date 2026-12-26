#include "world.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>

using namespace std::chrono_literals;

namespace {

net::Address toAddress(const std::uint16_t place) {
  net::Address address{.ip = {}, .scope = 0, .port = World::kPort};
  address.ip[0] = std::byte{0xFD}; // Private, see RFC 4193.
  address.ip[14] = static_cast<std::byte>(place >> 8);
  address.ip[15] = static_cast<std::byte>(place);
  return address;
}

net::Address toTailnetAddress(const World::Host host) {
  net::Address address{.ip = {}, .scope = 0, .port = World::kPort};
  constexpr std::array kRange{0xFD, 0x7A, 0x11, 0x5C, 0xA1, 0xE0};
  std::ranges::transform(kRange, address.ip.begin(),
                         [](const int part) { return static_cast<std::byte>(part); });
  address.ip.back() = static_cast<std::byte>(host + 1);
  return address;
}

std::string hostOf(const net::Address& address) {
  const auto written = net::toString(address);
  return written.substr(1, written.rfind(']') - 1);
}

} // namespace

class World::Plug final : public net::Wire {
public:
  Plug(World& world, const Host host) : world_{world}, host_{host} {
    world_.computers_[host].plug = this;
  }
  ~Plug() override {
    if (auto& computer = world_.computers_[host_]; computer.plug == this) {
      computer.plug = nullptr;
    }
  }

  [[nodiscard]] std::uint16_t port() const override { return kPort; }
  void send(const net::Address& to, const net::ByteView packet) override {
    world_.send(host_, to, packet);
  }
  std::optional<Received> receive() override {
    if (inbox.empty()) {
      return std::nullopt;
    }
    auto received = std::move(inbox.front());
    inbox.pop_front();
    return received;
  }
  bool sendToAll(std::uint16_t, const net::ByteView packet) override {
    for (Host other = 0; other < world_.computers_.size(); ++other) {
      world_.send(host_, world_.address(other), packet);
    }
    return true;
  }
  bool wait(const net::Time until) override {
    if (!inbox.empty()) {
      return false;
    }
    wakeAt = until;
    waits = true;
    return true;
  }
  void wake() override { wakeAt = world_.now_; }
  [[nodiscard]] net::Time now() const override { return world_.now_; }
  std::uint32_t pickNumber() override { return static_cast<std::uint32_t>(world_.random_()); }

  std::deque<Received> inbox;
  net::Time wakeAt{};
  bool waits{};

private:
  World& world_;
  Host host_;
};

World::Host World::add() {
  computers_.push_back({.place = ++lastPlace_, .run = {}});
  return computers_.size() - 1;
}

std::unique_ptr<net::Wire> World::plug(const Host host) {
  return std::make_unique<Plug>(*this, host);
}

void World::start(const Host host, std::function<void()> run) {
  computers_[host].run = std::move(run);
}

void World::crash(const Host host) {
  computers_[host].run = nullptr;
}

net::Address World::address(const Host host) const {
  return toAddress(computers_[host].place);
}

std::vector<net::Address> World::lookUp(const std::string& name) const {
  for (Host host = 0; host < computers_.size(); ++host) {
    // By a name, or by an address without its port.
    if (name == std::to_string(host) || name == hostOf(address(host))) {
      return {address(host)};
    }
    if (name == hostOf(tailnetAddress(host))) {
      return {tailnetAddress(host)};
    }
  }
  return {};
}

net::Address World::tailnetAddress(const Host host) const {
  return toTailnetAddress(host);
}

void World::leaveLocalNetwork(const Host host, const bool isAway) {
  computers_[host].isAway = isAway;
}

World::Host World::hostAt(const net::Address& address) const {
  Host host = 0;
  while (host < computers_.size() && toAddress(computers_[host].place) != address &&
         toTailnetAddress(host) != address) {
    ++host;
  }
  return host;
}

void World::move(const Host host) {
  computers_[host].place = ++lastPlace_;
}

void World::cut(const Host host, const bool isCut) {
  computers_[host].isCut = isCut;
}

void World::send(const Host from, const net::Address& to, const net::ByteView packet) {
  const auto host = hostAt(to);
  if (host == computers_.size() || computers_[host].isCut || computers_[from].isCut) {
    return;
  }
  const bool inTailnet = to == tailnetAddress(host);
  if (!inTailnet && (computers_[host].isAway || computers_[from].isAway)) {
    return;
  }
  const auto sent = cables_[{from, host}].send(packet.size(), now_, options, random_);
  for (const auto arrival : sent.arrivals) {
    onTheWay_.emplace(arrival, Packet{inTailnet ? tailnetAddress(from) : address(from),
                                      to,
                                      {packet.begin(), packet.end()}});
  }
}

void World::step(const net::Time end) {
  auto next = end;
  for (auto& computer : computers_) {
    if (!computer.run || computer.plug == nullptr) {
      continue;
    }
    if (computer.plug->wakeAt <= now_ || !computer.plug->inbox.empty()) {
      computer.plug->waits = false;
      constexpr int kStuck = 100'000;
      for (int round = 0; !computer.plug->waits; ++round) {
        REQUIRE_MESSAGE(round < kStuck, "a program never waits");
        computer.run();
      }
    }
    next = std::min(next, computer.plug->wakeAt);
  }
  if (!onTheWay_.empty()) {
    next = std::min(next, onTheWay_.begin()->first);
  }
  // A timer in the past would stand still.
  now_ = std::max(next, now_ + 1us);
  while (!onTheWay_.empty() && onTheWay_.begin()->first <= now_) {
    auto packet = std::move(onTheWay_.begin()->second);
    onTheWay_.erase(onTheWay_.begin());
    const auto host = hostAt(packet.to);
    if (host < computers_.size() && computers_[host].plug != nullptr && computers_[host].run &&
        !computers_[host].isCut) {
      computers_[host].plug->inbox.push_back({packet.from, std::move(packet.bytes)});
    }
  }
}

void World::run(const std::chrono::microseconds time) {
  const auto end = now_ + time;
  while (now_ < end) {
    step(end);
  }
}

bool World::runUntil(const std::function<bool()>& happened, const std::chrono::microseconds most) {
  const auto end = now_ + most;
  while (!happened()) {
    if (now_ >= end) {
      return false;
    }
    step(end);
  }
  return true;
}
