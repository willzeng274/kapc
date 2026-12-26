#pragma once

#include "cable.hpp"

#include <net/wire.hpp>

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

// Computers on a network that a test controls, with one clock for all of them. It
// is not a real one, so hours pass in seconds, and the same seed always gives the
// same history.
class World {
public:
  explicit World(std::uint64_t seed) : random_{seed} {}

  // A computer, by its number.
  using Host = std::size_t;
  Host add();
  // Starts a program there, and ends the one that ran before without telling anyone.
  // run is called again and again. It should use the wire until wait returns true.
  [[nodiscard]] std::unique_ptr<net::Wire> plug(Host host);
  void start(Host host, std::function<void()> run);
  void crash(Host host);

  // Where it is, and by which name others can look it up.
  [[nodiscard]] net::Address address(Host host) const;
  [[nodiscard]] std::vector<net::Address> lookUp(const std::string& name) const;
  // Gives it another address, as a new network does. What is on its way is lost.
  void move(Host host);
  void cut(Host host, bool isCut);
  // Every computer is in a tailnet too. This one can only be reached there.
  void leaveLocalNetwork(Host host, bool isAway);
  [[nodiscard]] net::Address tailnetAddress(Host host) const;

  NetworkOptions options;
  std::mt19937_64& random() { return random_; }
  [[nodiscard]] net::Time now() const { return now_; }

  void run(std::chrono::microseconds time);
  // False if it did not happen in time.
  bool runUntil(const std::function<bool()>& happened, std::chrono::microseconds most);

  static constexpr std::uint16_t kPort = 48650;

private:
  class Plug;
  struct Computer {
    std::uint16_t place{}; // The end of its address.
    bool isCut{};
    bool isAway{}; // From the local network.
    std::function<void()> run;
    Plug* plug{};
  };
  struct Packet {
    net::Address from;
    net::Address to;
    net::Bytes bytes;
  };

  void step(net::Time end);
  [[nodiscard]] Host hostAt(const net::Address& address) const;
  void send(Host from, const net::Address& to, net::ByteView packet);

  std::mt19937_64 random_;
  net::Time now_{std::chrono::hours{1}};
  std::vector<Computer> computers_;
  std::uint16_t lastPlace_{};
  std::map<std::pair<Host, Host>, Cable> cables_;
  std::multimap<net::Time, Packet> onTheWay_;
};
