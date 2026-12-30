#include "world.hpp"

#include <net/relay_wire.hpp>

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

constexpr std::byte kOutside{0x20}; // Global addresses, see RFC 4291.
constexpr std::byte kStun{0xFF};

net::Address toOutsideAddress(const std::size_t home, const std::uint16_t port) {
  net::Address address{.ip = {}, .scope = 0, .port = port};
  address.ip[0] = kOutside;
  address.ip[15] = static_cast<std::byte>(home);
  return address;
}

bool isOutside(const net::Address& address) {
  return address.ip[0] == kOutside;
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
  void setOutside(const Outside outside) override {
    world_.computers_[host_].looksOutside = outside == Outside::look;
  }
  std::vector<net::Address> outside() override { return world_.outside(host_); }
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
  [[nodiscard]] std::uint64_t network() override { return world_.computers_[host_].place; }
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
    if (name == hostOf(relayAddress(host))) {
      return {relayAddress(host)};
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

void World::moveIn(const Host host, const std::size_t home) {
  computers_[host].home = home;
  homes_.try_emplace(home);
  move(host);
}

net::Address World::relayAddress(const Host host) const {
  net::Address address{.ip = {}, .scope = 0, .port = 1};
  constexpr std::array kRange{0xFD, int{'k'}, int{'a'}, int{'p'}};
  std::ranges::transform(kRange, address.ip.begin(),
                         [](const int part) { return static_cast<std::byte>(part); });
  address.ip.back() = static_cast<std::byte>(host + 1);
  return address;
}

net::Address World::goOut(const Host from, const net::Address& to) {
  const auto number = *computers_[from].home;
  auto& home = homes_[number];
  std::erase_if(home.openings, [&](const auto& each) {
    return !each.second.isForEveryone && now_ - each.second.usedAt > home.router.forgets;
  });
  const std::pair place{std::to_integer<Host>(to.ip[15]), to.port};
  // What came in from there is answered through the same port.
  auto found = std::ranges::find_if(home.openings, [&](const auto& each) {
    return each.second.host == from && each.second.isForEveryone &&
           each.second.sentTo.contains(place);
  });
  if (found == home.openings.end()) {
    found = std::ranges::find_if(home.openings, [&](const auto& each) {
      return each.second.host == from && !each.second.isForEveryone &&
             (!home.router.changesPorts || each.second.to == to);
    });
  }
  if (found == home.openings.end()) {
    const auto only = home.router.changesPorts ? std::optional{to} : std::nullopt;
    found = home.openings.emplace(++home.lastPort, Opening{.host = from, .to = only}).first;
  }
  found->second.usedAt = now_;
  found->second.sentTo[place] = now_;
  return toOutsideAddress(number, found->first);
}

std::optional<World::Host> World::comeIn(const net::Address& from, const net::Address& to) {
  const auto home = homes_.find(std::to_integer<std::size_t>(to.ip[15]));
  if (home == homes_.end() || !home->second.router.lets) {
    return std::nullopt;
  }
  const auto opening = home->second.openings.find(to.port);
  if (opening == home->second.openings.end()) {
    return std::nullopt;
  }
  auto& [host, only, sentTo, usedAt, isForEveryone] = opening->second;
  const auto sent = sentTo.find({std::to_integer<Host>(from.ip[15]), from.port});
  if (!isForEveryone &&
      (sent == sentTo.end() || now_ - sent->second > home->second.router.forgets)) {
    return std::nullopt;
  }
  if (isForEveryone) {
    sentTo[{std::to_integer<Host>(from.ip[15]), from.port}] = now_;
  }
  return host;
}

std::vector<net::Address> World::outside(const Host host) {
  const auto& computer = computers_[host];
  if (!computer.home || !computer.looksOutside) {
    return {};
  }
  std::vector<net::Address> result{address(host)};
  auto& home = homes_[*computer.home];
  if (home.router.lets) {
    result.push_back(goOut(host, toOutsideAddress(std::to_integer<std::size_t>(kStun), 1)));
    if (home.router.opens) {
      home.openings.try_emplace(World::kPort, Opening{.host = host, .isForEveryone = true});
      result.push_back(toOutsideAddress(*computer.home, World::kPort));
    }
  }
  return result;
}

void World::deliver(const Host from, const Host to, const net::Address& as,
                    const net::ByteView packet, const std::chrono::microseconds longer) {
  const auto sent = cables_[{from, to}].send(packet.size(), now_, options, random_);
  for (const auto arrival : sent.arrivals) {
    onTheWay_.emplace(arrival + longer, Packet{to, as, {packet.begin(), packet.end()}});
  }
}

void World::send(const Host from, const net::Address& to, const net::ByteView packet) {
  const auto& own = computers_[from];
  if (own.isCut) {
    return;
  }
  if (net::isAtRelay(to)) {
    const auto host = std::to_integer<Host>(to.ip.back()) - 1;
    constexpr auto kDetour = 60ms;
    if (!isRelayCut_ && host < computers_.size() && !computers_[host].isCut) {
      deliver(from, host, relayAddress(from), packet, kDetour);
    }
    return;
  }
  if (isOutside(to)) {
    if (own.home && homes_[*own.home].router.lets) {
      const auto as = goOut(from, to);
      if (const auto host = comeIn(as, to); host && !computers_[*host].isCut) {
        deliver(from, *host, as, packet, 0us);
      }
    }
    return;
  }
  const auto host = hostAt(to);
  if (host == computers_.size() || computers_[host].isCut) {
    return;
  }
  const bool inTailnet = to == tailnetAddress(host);
  if (!inTailnet && (computers_[host].isAway || own.isAway || computers_[host].home != own.home)) {
    return;
  }
  deliver(from, host, inTailnet ? tailnetAddress(from) : address(from), packet, 0us);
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
    const auto host = packet.host;
    if (computers_[host].plug != nullptr && computers_[host].run && !computers_[host].isCut) {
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
