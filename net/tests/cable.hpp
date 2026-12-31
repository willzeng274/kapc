#pragma once

#include <net/link.hpp>

#include <chrono>
#include <cstddef>
#include <random>
#include <vector>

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
  bool likeWifi{}; // As it was measured, see wifi.hpp.
  bool likeFar{};
  std::chrono::microseconds startsAt{0}; // Where in what was measured, and in the stops.
  bool isShared{}; // With a file that someone copies, which takes all that it can get.
};

// One direction between two computers.
class Cable {
public:
  struct Sent {
    std::chrono::microseconds waits{}; // Before it leaves.
    std::vector<net::Time> arrivals{}; // None if it is lost, two if it is copied.
  };
  Sent send(std::size_t size, net::Time now, const NetworkOptions& options,
            std::mt19937_64& random);

private:
  // As TCP does. It sends more and more until a packet is lost, and then half as much.
  void copyFile(net::Time now, const NetworkOptions& options);

  net::Time freeAt_{};
  net::Time nextOfFile_{};
  net::Time halvedAt_{};
  double fileWindow_{10};   // In packets.
  net::Time lastArrival_{}; // Real Wi-Fi keeps the order.
};
