#pragma once

#include <net/handshake.hpp>
#include <net/link.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <vector>

// A network that behaves exactly the same every time, and two computers on it.

struct NetworkOptions {
  std::chrono::microseconds delay{10'000};
  std::chrono::microseconds jitter{0}; // Added at random, so packets change places.
  double loss{0};
  double copies{0};
  double bytesPerSecond{1e9 / 8};
  std::chrono::microseconds longestQueue{200'000}; // Packets that would wait longer are lost.
  // Wi-Fi often stops for a moment, to save power or to look at other channels.
  std::chrono::microseconds freezeEvery{0};
  std::chrono::microseconds freezeFor{0};
};

class Network {
public:
  explicit Network(NetworkOptions options, std::uint64_t seed = 1);

  struct Side {
    net::Link link;
    std::vector<net::Event> events{};
    std::uint64_t bytesSent{};
    std::size_t largestPacket{};
    std::vector<std::chrono::microseconds> waits{}; // In the queue, for each packet.
  };
  Side& a() { return *a_; }
  Side& b() { return *b_; }
  [[nodiscard]] net::Time now() const { return now_; }
  NetworkOptions& options() { return options_; }
  // Runs at least every millisecond, to send things as time passes.
  std::function<void()> onStep;

  void run(std::chrono::microseconds time);
  // False if it did not happen in time.
  bool runUntil(const std::function<bool()>& happened, std::chrono::microseconds most);

private:
  struct Cable {
    net::Time freeAt{};
  };
  struct Packet {
    bool toB{};
    net::Bytes bytes;
  };

  void step(net::Time end);
  void pump(Side& from, Cable& cable, bool toB);
  // When a packet can leave that would otherwise leave now.
  [[nodiscard]] net::Time afterFreeze(net::Time time) const;

  NetworkOptions options_;
  std::mt19937_64 random_;
  net::Time now_{std::chrono::hours{1}};
  std::unique_ptr<Side> a_;
  std::unique_ptr<Side> b_;
  Cable toA_;
  Cable toB_;
  std::multimap<net::Time, Packet> onTheWay_;
};
