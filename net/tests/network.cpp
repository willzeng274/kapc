#include "network.hpp"

#include <doctest/doctest.h>

#include <algorithm>

using namespace std::chrono_literals;

Network::Network(const NetworkOptions options, const std::uint64_t seed)
    : options_{options}, random_{seed} {
  net::Handshake caller{net::Handshake::Role::caller, net::makeKeyPair(), {}};
  net::Handshake answerer{net::Handshake::Role::answerer, net::makeKeyPair(), {}};
  REQUIRE(answerer.read(caller.write()));
  REQUIRE(caller.read(answerer.write()));
  REQUIRE(answerer.read(caller.write()));
  a_.reset(new Side{net::Link{caller.ciphers(), now_}});
  b_.reset(new Side{net::Link{answerer.ciphers(), now_}});
}

net::Time Network::afterFreeze(const net::Time time) const {
  if (options_.freezeEvery == 0us) {
    return time;
  }
  const auto place = time.time_since_epoch() % options_.freezeEvery;
  return place < options_.freezeFor ? time + (options_.freezeFor - place) : time;
}

void Network::pump(Side& from, Cable& cable, const bool toB) {
  const auto chance = [&](const double probability) {
    return std::uniform_real_distribution<>{}(random_) < probability;
  };
  while (auto packet = from.link.takePacket(now_)) {
    from.bytesSent += packet->size();
    from.largestPacket = std::max(from.largestPacket, packet->size());
    const auto start = afterFreeze(std::max(cable.freeAt, now_));
    if (chance(options_.loss) || start - now_ > options_.longestQueue) {
      continue;
    }
    from.waits.push_back(std::chrono::duration_cast<std::chrono::microseconds>(start - now_));
    cable.freeAt =
        start + std::chrono::duration_cast<net::Clock::duration>(std::chrono::duration<double>{
                    static_cast<double>(packet->size()) / options_.bytesPerSecond});
    const int copies = chance(options_.copies) ? 2 : 1;
    for (int copy = 0; copy < copies; ++copy) {
      const auto extra = std::chrono::microseconds{static_cast<std::int64_t>(
          random_() % static_cast<std::uint64_t>(options_.jitter.count() + 1))};
      onTheWay_.emplace(cable.freeAt + options_.delay + extra, Packet{toB, *packet});
    }
  }
}

void Network::step(const net::Time end) {
  if (onStep) {
    onStep();
  }
  pump(*a_, toB_, true);
  pump(*b_, toA_, false);
  auto next = std::min({end, a_->link.wakeAt(), b_->link.wakeAt()});
  if (onStep) {
    next = std::min(next, now_ + 1ms);
  }
  if (!onTheWay_.empty()) {
    next = std::min(next, onTheWay_.begin()->first);
  }
  // A timer in the past would stand still.
  now_ = std::max(next, now_ + 1us);
  while (!onTheWay_.empty() && onTheWay_.begin()->first <= now_) {
    const auto packet = std::move(onTheWay_.begin()->second);
    onTheWay_.erase(onTheWay_.begin());
    static_cast<void>((packet.toB ? b_ : a_)->link.receive(packet.bytes, now_));
  }
  for (auto* side : {a_.get(), b_.get()}) {
    while (auto event = side->link.takeEvent()) {
      side->events.push_back(std::move(*event));
    }
  }
}

void Network::run(const std::chrono::microseconds time) {
  const auto end = now_ + time;
  while (now_ < end) {
    step(end);
  }
}

bool Network::runUntil(const std::function<bool()>& happened,
                       const std::chrono::microseconds most) {
  const auto end = now_ + most;
  while (!happened()) {
    if (now_ >= end) {
      return false;
    }
    step(end);
  }
  return true;
}
