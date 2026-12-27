#include "platform.hpp"

#include <net/socket.hpp>
#include <net/tailnet_wire.hpp>

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

using namespace std::chrono_literals;

namespace {

// Does what the proxy of Tailscale does, for one that asks. Everyone in this tailnet is
// on this computer, at the port that is in the address.
class Proxy {
public:
  Proxy() {
    sockaddr_in raw{};
    socklen_t size = sizeof(raw);
    raw.sin_family = AF_INET;
    raw.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(listener_, reinterpret_cast<const sockaddr*>(&raw), size) == 0);
    REQUIRE(::listen(listener_, 1) == 0);
    ::getsockname(listener_, reinterpret_cast<sockaddr*>(&raw), &size);
    port = ntohs(raw.sin_port);
    thread_ = std::thread{[this] { run(); }};
  }
  ~Proxy() {
    stopping_ = true;
    thread_.join();
    net::closeDescriptor(listener_);
  }
  std::uint16_t port{};
  std::atomic<int> carried{};

private:
  static bool isReady(const net::Descriptor descriptor) {
    pollfd waiting{descriptor, POLLIN, 0};
    return net::waitFor(&waiting, 1, 5) > 0;
  }

  void run() {
    while (!isReady(listener_)) {
      if (stopping_) {
        return;
      }
    }
    const auto client = ::accept(listener_, nullptr, nullptr);
    std::array<char, 16> asked;
    ::recv(client, asked.data(), 3, MSG_WAITALL);
    ::send(client, "\5\0", 2, 0);
    ::recv(client, asked.data(), 10, MSG_WAITALL);
    const auto relayPort = relay_->port();
    const std::array<char, 10> answer{5,
                                      0,
                                      0,
                                      1,
                                      127,
                                      0,
                                      0,
                                      1,
                                      static_cast<char>(relayPort >> 8),
                                      static_cast<char>(relayPort & 0xFF)};
    ::send(client, answer.data(), answer.size(), 0);

    net::Address asker;
    net::Bytes front;
    while (!stopping_) {
      relay_->wait(net::Clock::now() + 5ms);
      while (const auto received = relay_->receive()) {
        auto packet = received->packet;
        constexpr std::size_t kFront = 10;
        if (front.empty() || received->from == asker) {
          asker = received->from;
          front.assign(packet.begin(), packet.begin() + kFront);
          packet.erase(packet.begin(), packet.begin() + kFront);
          auto to = asker;
          to.port = static_cast<std::uint16_t>(std::to_integer<unsigned>(front[8]) << 8 |
                                               std::to_integer<unsigned>(front[9]));
          relay_->send(to, packet);
        } else {
          packet.insert(packet.begin(), front.begin(), front.end());
          relay_->send(asker, packet);
        }
        ++carried;
      }
    }
    net::closeDescriptor(client);
  }

  net::Descriptor listener_{::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
  std::optional<net::Socket> relay_{net::Socket::open(0)};
  std::atomic<bool> stopping_{};
  std::thread thread_;
};

std::optional<net::Wire::Received> receive(net::Wire& wire) {
  for (const auto end = net::Clock::now() + 2s; net::Clock::now() < end;) {
    if (auto received = wire.receive()) {
      return received;
    }
    wire.wait(net::Clock::now() + 5ms);
  }
  return std::nullopt;
}

} // namespace

TEST_CASE("addresses of a tailnet are known") {
  const auto isIn = [](const char* const text) {
    CHECK(net::isInTailnet(text) == net::isInTailnet(net::lookUp(text, 1).at(0)));
    return net::isInTailnet(text);
  };
  CHECK(isIn("100.64.0.1"));
  CHECK(isIn("100.127.255.254"));
  CHECK(isIn("fd7a:115c:a1e0::1"));
  CHECK(!isIn("100.63.0.1"));
  CHECK(!isIn("100.128.0.1"));
  CHECK(!isIn("192.168.0.1"));
  CHECK(!isIn("fd7a:115c:a1e1::1"));
}

TEST_CASE("packets for a tailnet take the way through the proxy, and back") {
  Proxy proxy;
  net::TailnetWire wire{std::make_unique<net::Socket>(*net::Socket::open(0)), proxy.port, true};
  auto other = net::Socket::open(0);
  REQUIRE(other);
  for (const auto end = net::Clock::now() + 2s; !wire.usesProxy() && net::Clock::now() < end;) {
    std::this_thread::sleep_for(1ms);
  }
  REQUIRE(wire.usesProxy());
  const auto there = net::lookUp("100.64.0.9", other->port()).at(0);
  const net::Bytes question(1000, std::byte{1});
  wire.send(there, question);
  const auto arrived = receive(*other);
  REQUIRE(arrived);
  CHECK(arrived->packet == question);
  other->send(arrived->from, net::Bytes(5, std::byte{2}));
  const auto answer = receive(wire);
  REQUIRE(answer);
  CHECK((answer->from == there));
  CHECK(answer->packet == net::Bytes(5, std::byte{2}));
  CHECK(proxy.carried == 2);

  // Everyone else is reached as before.
  wire.send(net::lookUp("127.0.0.1", other->port()).at(0), question);
  CHECK(receive(*other));
  CHECK(proxy.carried == 2);
}

TEST_CASE("an address can come with a port") {
  const auto is = [](const std::string& text, const std::string& host,
                     const std::optional<std::uint16_t> port) {
    const auto place = net::split(text);
    return place.host == host && place.port == port;
  };
  CHECK(is("mini.local", "mini.local", {}));
  CHECK(is("mini.local:5000", "mini.local", 5000));
  CHECK(is("10.0.0.7:5000", "10.0.0.7", 5000));
  CHECK(is("fd7a::1", "fd7a::1", {}));
  CHECK(is("[fd7a::1]", "fd7a::1", {}));
  CHECK(is("[fd7a::1]:5000", "fd7a::1", 5000));
  for (const std::string& odd :
       {"mini:", "mini:0", "mini:70000", "mini:12x", ":", "", "["}) {
    CHECK(!net::split(odd).port);
  }
}
