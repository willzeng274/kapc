#include "platform.hpp"
#include "raw.hpp"

#include <net/relay_wire.hpp>
#include <net/socket.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr std::size_t kAddress = 16;

// Does what a real relay does, for a few computers.
class Relay {
public:
  Relay() {
    net::startNetworking();
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN); // It writes to computers that left, as any server.
#endif
    listener_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in raw{};
    socklen_t size = sizeof(raw);
    raw.sin_family = AF_INET;
    raw.sin_addr.s_addr = htonl(INADDR_ANY);
    REQUIRE(::bind(listener_, reinterpret_cast<const sockaddr*>(&raw), size) == 0);
    REQUIRE(::listen(listener_, 4) == 0);
    ::getsockname(listener_, reinterpret_cast<sockaddr*>(&raw), &size);
    port = ntohs(raw.sin_port);
    url = "http://127.0.0.1:" + std::to_string(port) + "/relay";
    thread_ = std::thread{[this] {
      while (!stopping_) {
        look();
      }
      for (const auto& all : {guests_, forgotten_}) {
        std::ranges::for_each(all, [](const auto& guest) { net::closeDescriptor(guest.socket); });
      }
      net::closeDescriptor(listener_);
    }};
  }
  ~Relay() {
    stopping_ = true;
    thread_.join();
  }

  std::string url;
  std::uint16_t port{};
  std::atomic<bool> hangsUp{};        // On everyone, once.
  std::atomic<bool> forgets{};        // Everyone who is there, without a word to them, once.
  std::atomic<const char*> refusal{}; // For everyone who comes, if any.
  std::string nearby{};               // What it says about a shorter way.
  bool isNearFaster{true};
  std::atomic<int> joined{};

private:
  struct Guest {
    net::Descriptor socket;
    std::string arrived{};
    bool isOpen{};
    std::string address{}; // Empty until it told its secret.
  };

  static bool isReady(const net::Descriptor socket, const int milliseconds) {
    pollfd waiting{socket, POLLIN, 0};
    return net::waitFor(&waiting, 1, milliseconds) > 0;
  }
  static void send(const Guest& to, const std::string& bytes) {
    ::send(to.socket, bytes.data(), static_cast<net::BufferSize>(bytes.size()), 0);
  }
  static void sendMessage(const Guest& to, const std::string& message) {
    std::string bytes = "\x82";
    if (message.size() > 125) {
      bytes += '\x7E';
      bytes += static_cast<char>(message.size() >> 8);
    }
    bytes += static_cast<char>(message.size() & 0xFF);
    send(to, bytes + message);
  }

  void look() {
    if (isReady(listener_, 1)) {
      guests_.push_back({.socket = ::accept(listener_, nullptr, nullptr)});
    }
    for (auto& guest : guests_) {
      std::array<char, 4096> part;
      while (isReady(guest.socket, 0)) {
        const auto size = ::recv(guest.socket, part.data(), part.size(), 0);
        if (size <= 0) {
          break;
        }
        guest.arrived.append(part.data(), static_cast<std::size_t>(size));
      }
      read(guest);
    }
    if (forgets.exchange(false)) {
      std::ranges::move(guests_, std::back_inserter(forgotten_));
      guests_.clear();
    }
    if (hangsUp.exchange(false)) {
      std::ranges::for_each(guests_, [](const auto& guest) { net::closeDescriptor(guest.socket); });
      guests_.clear();
    }
  }

  void read(Guest& guest) {
    if (const auto end = guest.arrived.find("\r\n\r\n");
        !guest.isOpen && end != std::string::npos) {
      guest.arrived.erase(0, end + 4);
      if (const char* const status = refusal) {
        return send(guest, std::string{"HTTP/1.1 "} + status + "\r\ncontent-length: 0\r\n\r\n");
      }
      guest.isOpen = true;
      sockaddr_storage from{};
      socklen_t size = sizeof(from);
      ::getpeername(guest.socket, reinterpret_cast<sockaddr*>(&from), &size);
      if (!nearby.empty() && isNearFaster && net::isLoopback(net::fromRaw(from))) {
        std::this_thread::sleep_for(
            500ms); // As through the internet, and long enough for a busy computer.
      }
      send(guest, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n" +
                      (nearby.empty() ? "" : "Kapc-Near: " + nearby + "\r\n") + "\r\n");
    }
    while (guest.isOpen && guest.arrived.size() >= 2) {
      const auto at = [&](const std::size_t place) {
        return static_cast<std::size_t>(static_cast<unsigned char>(guest.arrived[place]));
      };
      std::size_t start = 2;
      auto size = at(1) & 0x7F;
      if (size == 126) {
        start = 4;
        size = guest.arrived.size() < start ? 0xFFFF : at(2) << 8 | at(3);
      }
      constexpr std::size_t kMask = 4;
      if (guest.arrived.size() < start + kMask + size) {
        return;
      }
      auto message = guest.arrived.substr(start + kMask, size);
      for (std::size_t place = 0; place < size; ++place) {
        message[place] ^= guest.arrived[start + place % kMask];
      }
      const auto kind = at(0) & 0x0F;
      guest.arrived.erase(0, start + kMask + size);
      if (kind == 2) {
        on(guest, message);
      } else if (kind == 8) {
        send(guest, std::string{"\x88\0", 2});
      }
    }
  }

  void on(Guest& guest, const std::string& message) {
    if (guest.address.empty()) {
      guest.address = "\xFDkap" + message.substr(0, kAddress - 4);
      ++joined;
      sendMessage(guest, guest.address);
      return send(guest, std::string{"\x89\0", 2}); // Asks whether it is there.
    }
    for (const auto& other : guests_) {
      if (other.address == message.substr(0, kAddress)) {
        sendMessage(other, guest.address + message.substr(kAddress));
      }
    }
  }

  net::Descriptor listener_{};
  std::vector<Guest> guests_;
  std::vector<Guest> forgotten_;
  std::atomic<bool> stopping_{};
  std::thread thread_;
};

net::RelayWire wireTo(const std::string& url) {
  auto socket = net::Socket::open(0);
  REQUIRE(socket);
  return {std::make_unique<net::Socket>(std::move(*socket)),
          {.url = url, .secret = net::makeKeyPair().secret}};
}

// What arrives within a second.
std::optional<net::Wire::Received> receive(net::Wire& wire) {
  const auto end = net::Clock::now() + 1s;
  auto received = wire.receive();
  while (!received && net::Clock::now() < end) {
    wire.wait(end);
    received = wire.receive();
  }
  return received;
}

net::Address addressOf(net::RelayWire& wire) {
  const auto end = net::Clock::now() + 10s;
  while (!wire.address() && net::Clock::now() < end) {
    wire.wait(end);
  }
  REQUIRE(wire.address());
  return *wire.address();
}

} // namespace

TEST_CASE("packets go through a relay, and back to where they came from") {
  Relay relay;
  auto home = wireTo(relay.url);
  home.beCalled(true);
  auto away = wireTo(relay.url);
  const auto address = addressOf(home);
  CHECK(net::isAtRelay(address));
  CHECK(!away.address()); // Nobody needs it yet.
  for (const std::size_t size : {std::size_t{1}, std::size_t{200}, net::kLargestPacket}) {
    const net::Bytes packet(size, std::byte{42});
    away.send(address, packet); // The first one waits until there is a connection.
    const auto arrived = receive(home);
    REQUIRE(arrived);
    CHECK(arrived->packet == packet);
    home.send(arrived->from, packet);
    const auto back = receive(away);
    REQUIRE(back);
    CHECK(back->packet == packet);
    CHECK((back->from == address));
  }
}

TEST_CASE("a computer comes back to the relay with the same address") {
  Relay relay;
  auto home = wireTo(relay.url);
  home.beCalled(true);
  const auto address = addressOf(home);
  relay.hangsUp = true;
  const auto end = net::Clock::now() + 5s;
  while (home.address() && net::Clock::now() < end) {
    home.wait(end);
  }
  CHECK(!home.address());
  CHECK((addressOf(home) == address));
}

#ifndef _WIN32 // There the system notices it.
TEST_CASE("a connection to the relay that died without a word is replaced") {
  Relay relay;
  auto home = wireTo(relay.url);
  auto away = wireTo(relay.url);
  home.beCalled(true);
  away.beCalled(true);
  const auto address = addressOf(away);
  addressOf(home);
  relay.forgets = true;
  // Only what is sent can be missed.
  const net::Bytes packet{std::byte{7}};
  bool hasArrived = false;
  for (const auto end = net::Clock::now() + 15s; !hasArrived && net::Clock::now() < end;) {
    home.send(address, packet);
    away.send(address, packet);
    home.wait(net::Clock::now() + 50ms);
    away.wait(net::Clock::now() + 50ms);
    const auto arrived = away.receive();
    hasArrived = arrived && arrived->from != address;
  }
  CHECK(hasArrived);
}
#endif

TEST_CASE("a computer can go to another relay") {
  Relay first;
  Relay second;
  auto home = wireTo(first.url);
  home.beCalled(true);
  const auto address = addressOf(home);
  home.meetAt(second.url);
  CHECK(!home.address());
  CHECK((addressOf(home) == address)); // It comes from the secret.
  auto away = wireTo(second.url);
  away.send(address, net::Bytes(8, std::byte{1}));
  CHECK(receive(home));
}

#ifndef _WIN32 // Which does not try it.
// Only addresses of a private network are tried, and this computer has one if it is in any.
static std::optional<std::string> ownAddress(const std::uint16_t port) {
  for (const auto& raw : net::ownAddresses()) {
    auto address = net::fromRaw(raw);
    if (raw.ss_family == AF_INET && net::isPrivate(address)) {
      address.port = port;
      return net::toString(address);
    }
  }
  return std::nullopt;
}

TEST_CASE("a computer near the relay takes the short way, and the usual one when that ends") {
  Relay relay;
  auto home = wireTo(relay.url);
  auto away = wireTo(relay.url);
  const net::Bytes packet(8, std::byte{1});
  const auto passes = [&] {
    for (const auto end = net::Clock::now() + 10s; net::Clock::now() < end;) {
      away.send(addressOf(home), packet);
      home.wait(net::Clock::now() + 50ms);
      if (const auto arrived = home.receive()) {
        return true;
      }
    }
    return false;
  };
  const auto waitUntil = [&](const auto& happened) {
    for (const auto end = net::Clock::now() + 10s; !happened() && net::Clock::now() < end;) {
      home.wait(net::Clock::now() + 50ms);
    }
    return happened();
  };

  SUBCASE("it is the same relay") {
    const auto nearby = ownAddress(relay.port);
    if (!nearby) {
      return;
    }
    relay.nearby = "http://" + *nearby;
    home.beCalled(true);
    CHECK(waitUntil([&] { return relay.joined == 2; }));
    CHECK(passes());
    relay.hangsUp = true;
    CHECK(waitUntil([&] { return relay.joined >= 4; }));
    CHECK(passes());
  }
  SUBCASE("it is the same relay, but not faster there") {
    relay.isNearFaster = false;
    relay.nearby = "http://" + ownAddress(relay.port).value_or("192.168.255.254:9");
    home.beCalled(true);
    CHECK(passes());
    CHECK(relay.joined == 2);
  }
  SUBCASE("nobody is there") {
    relay.nearby = "http://192.168.255.254:9";
    home.beCalled(true);
    CHECK(passes());
    CHECK(relay.joined == 2); // One for each computer.
  }
  SUBCASE("it is not in a private network") {
    relay.nearby = "http://203.0.113.7:80";
    home.beCalled(true);
    CHECK(passes());
    CHECK(relay.joined == 2);
  }
}
#endif

TEST_CASE("what is not at the relay goes the usual way, and wake ends a wait") {
  Relay relay;
  auto one = wireTo(relay.url);
  one.beCalled(true);
  auto other = wireTo(relay.url);
  static_cast<void>(addressOf(one));
  const net::Bytes packet(8, std::byte{1});
  one.send(net::lookUp("127.0.0.1", other.port()).front(), packet);
  const auto arrived = receive(other);
  REQUIRE(arrived);
  CHECK(!net::isAtRelay(arrived->from));
  one.wake();
  CHECK(one.wait(net::Clock::now() + 10s));
}

TEST_CASE("whoever is refused by a relay knows why, and gets in later") {
  using Problem = net::RelayWire::Problem;
  Relay relay;
  const auto waitUntil = [](net::RelayWire& wire, const auto& happened) {
    for (const auto end = net::Clock::now() + 10s; !happened() && net::Clock::now() < end;) {
      wire.wait(net::Clock::now() + 50ms);
    }
    return happened();
  };
  for (const auto& [status, problem] : {std::pair{"429 Too Many Requests", Problem::crowded},
                                        std::pair{"503 Service Unavailable", Problem::full},
                                        std::pair{"404 Not Found", Problem::unreachable}}) {
    CAPTURE(status);
    relay.refusal = status;
    auto wire = wireTo(relay.url);
    CHECK(!wire.problem());
    wire.beCalled(true);
    CHECK(waitUntil(wire, [&] { return wire.problem() == problem; }));
    CHECK(!wire.address());
    relay.refusal = nullptr;
    CHECK(waitUntil(wire, [&] { return wire.address() && !wire.problem(); }));
  }
}

// KAPC_TEST_RELAY names a kapc-relay that lets two computers in, as with --per-address 2.
TEST_CASE("a real relay passes packets on, and refuses one too many" *
          doctest::skip(std::getenv("KAPC_TEST_RELAY") == nullptr)) {
  const std::string url = std::getenv("KAPC_TEST_RELAY");
  auto home = wireTo(url);
  home.beCalled(true);
  const auto address = addressOf(home);
  auto away = wireTo(url);
  const net::Bytes packet(net::kLargestPacket, std::byte{42});
  away.send(address, packet);
  const auto arrived = receive(home);
  REQUIRE(arrived);
  CHECK(arrived->packet == packet);
  home.send(arrived->from, packet);
  CHECK(receive(away).has_value());

  auto third = wireTo(url);
  third.beCalled(true);
  for (const auto end = net::Clock::now() + 5s; !third.problem() && net::Clock::now() < end;) {
    third.wait(net::Clock::now() + 50ms);
  }
  CHECK(third.problem() == net::RelayWire::Problem::crowded);
}
