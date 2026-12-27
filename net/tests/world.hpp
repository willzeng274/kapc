#pragma once

#include "cable.hpp"

#include <net/wire.hpp>

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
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

  // Between a home and the internet. Computers in the same home see each other, and others only
  // reach them through what the router lets in.
  struct Router {
    bool changesPorts{};                           // Another one for each destination.
    bool lets{true};                               // UDP through at all.
    bool opens{};                                  // A port for everyone, when it is asked for one.
    std::chrono::microseconds forgets{30'000'000}; // What was quiet for so long.
  };
  void moveIn(Host host, std::size_t home);
  void setRouter(std::size_t home, const Router& router) { homes_[home].router = router; }
  // What passes packets on for everyone, slowly.
  [[nodiscard]] net::Address relayAddress(Host host) const;
  void cutRelay(bool isCut) { isRelayCut_ = isCut; }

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
    std::optional<std::size_t> home{};
    bool looksOutside{};
    std::function<void()> run;
    Plug* plug{};
  };
  struct Packet {
    Host host{};
    net::Address from;
    net::Bytes bytes;
  };

  struct Opening {
    Host host{};
    std::optional<net::Address> to{}; // The only one it is for, if the router changes ports.
    std::map<std::pair<Host, std::uint16_t>, net::Time> sentTo{}; // By place and port outside.
    net::Time usedAt{};
    bool isForEveryone{};
  };
  struct Home {
    Router router;
    std::map<std::uint16_t, Opening> openings{}; // By their port outside.
    std::uint16_t lastPort{20'000};
  };

  void step(net::Time end);
  // The address that a computer has outside when it sends there.
  net::Address goOut(Host from, const net::Address& to);
  // The computer that gets it, if the router lets it in.
  [[nodiscard]] std::optional<Host> comeIn(const net::Address& from, const net::Address& to);
  [[nodiscard]] std::vector<net::Address> outside(Host host);
  void deliver(Host from, Host to, const net::Address& as, net::ByteView packet,
               std::chrono::microseconds longer);
  [[nodiscard]] Host hostAt(const net::Address& address) const;
  void send(Host from, const net::Address& to, net::ByteView packet);

  std::mt19937_64 random_;
  net::Time now_{std::chrono::hours{1}};
  std::vector<Computer> computers_;
  std::map<std::size_t, Home> homes_;
  bool isRelayCut_{};
  std::uint16_t lastPlace_{};
  std::map<std::pair<Host, Host>, Cable> cables_;
  std::multimap<net::Time, Packet> onTheWay_;
};
