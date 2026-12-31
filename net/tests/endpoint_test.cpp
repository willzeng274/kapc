#include "platform.hpp"

#include <net/endpoint.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <thread>
#include <variant>

using namespace std::chrono_literals;
using net::Clock;
using net::Endpoint;

namespace {

Endpoint makeEndpoint(const net::KeyPair& own = net::makeKeyPair()) {
  auto socket = net::Socket::open(0);
  REQUIRE(socket);
  return Endpoint{std::move(*socket), own};
}

net::Address here(const std::string& host, const Endpoint& endpoint) {
  const auto addresses = net::lookUp(host, endpoint.port());
  REQUIRE(!addresses.empty());
  return addresses.front();
}

// Runs both until one of them has an event of this kind.
template <typename Kind> std::optional<Kind> next(Endpoint& wanted, Endpoint& other) {
  const auto end = Clock::now() + 5s;
  while (Clock::now() < end) {
    static_cast<void>(other.run(Clock::now()));
    if (const auto event = wanted.run(Clock::now() + 1ms)) {
      if (const auto* kind = std::get_if<Kind>(&*event)) {
        return *kind;
      }
    }
  }
  return std::nullopt;
}

} // namespace

TEST_CASE("addresses") {
  const auto ipv4 = net::lookUp("192.0.2.7", 80);
  REQUIRE(ipv4.size() == 1);
  CHECK(net::toString(ipv4[0]) == "192.0.2.7:80");
  const auto ipv6 = net::lookUp("2001:db8::1", 80);
  REQUIRE(ipv6.size() == 1);
  CHECK(net::toString(ipv6[0]) == "[2001:db8::1]:80");
  CHECK(net::lookUp("no such host", 80).empty());
}

TEST_CASE("a port can only be used once") {
  const auto first = net::Socket::open(0);
  REQUIRE(first);
  CHECK(!net::Socket::open(first->port()));
}

TEST_CASE("a port that another program uses for IPv4 cannot be used") {
  net::startNetworking();
  const auto other = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in address{};
  socklen_t size = sizeof(address);
  address.sin_family = AF_INET;
  REQUIRE(::bind(other, reinterpret_cast<const sockaddr*>(&address), size) == 0);
  REQUIRE(::getsockname(other, reinterpret_cast<sockaddr*>(&address), &size) == 0);
  CHECK(!net::Socket::open(ntohs(address.sin_port)));
  net::closeDescriptor(other);
}

#ifdef __APPLE__
TEST_CASE("Tailscale may have the port for what this computer sends to itself, but not later") {
  const auto bindLocal = [](const std::uint16_t port) {
    const auto descriptor = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const bool works = ::bind(descriptor, reinterpret_cast<const sockaddr*>(&address), size) == 0;
    ::getsockname(descriptor, reinterpret_cast<sockaddr*>(&address), &size);
    return std::pair{works ? descriptor : net::kNoDescriptor, ntohs(address.sin_port)};
  };
  const auto port = net::Socket::open(0)->port(); // Nobody else has this one.
  const auto before = bindLocal(port).first;
  REQUIRE(before != net::kNoDescriptor);
  CHECK(net::Socket::open(port));
  net::closeDescriptor(before);

  auto socket = net::Socket::open(port);
  REQUIRE(socket);
  CHECK(bindLocal(port).first == net::kNoDescriptor);
  // And what this computer sends to itself still arrives.
  auto other = net::Socket::open(0);
  other->send(net::lookUp("127.0.0.1", port).at(0), net::Bytes(5));
  socket->wait(net::Clock::now() + std::chrono::seconds{1});
  CHECK(socket->receive());
}
#endif

TEST_CASE("one computer calls another") {
  const auto callerKey = net::makeKeyPair();
  const auto answererKey = net::makeKeyPair();
  auto caller = makeEndpoint(callerKey);
  auto answerer = makeEndpoint(answererKey);

  for (const auto* host : {"127.0.0.1", "::1"}) {
    CAPTURE(host);
    const auto id = caller.call(here(host, answerer));
    CHECK(caller.link(id) == nullptr);

    const auto atAnswerer = next<net::Connected>(answerer, caller);
    REQUIRE(atAnswerer);
    CHECK(!atAnswerer->weCalled);
    CHECK(atAnswerer->other == callerKey.open);
    REQUIRE(caller.link(id) != nullptr);

    // Both ways.
    const net::Bytes message(5000, std::byte{7});
    caller.link(id)->send(net::Stream::control, message);
    const auto received = next<net::Received>(answerer, caller);
    REQUIRE(received);
    CHECK(received->id == atAnswerer->id);
    CHECK(std::get<net::MessageReceived>(received->event).message == message);

    answerer.link(atAnswerer->id)->send(net::Stream::input, message);
    CHECK(next<net::Received>(caller, answerer));

    caller.close(id);
    const auto closed = next<net::Closed>(answerer, caller);
    REQUIRE(closed);
    CHECK(closed->id == atAnswerer->id);
    CHECK(answerer.link(closed->id) == nullptr);
  }
}

TEST_CASE("the caller learns who answered, and both have the same transcript") {
  const auto answererKey = net::makeKeyPair();
  auto caller = makeEndpoint();
  auto answerer = makeEndpoint(answererKey);
  static_cast<void>(caller.call(here("::1", answerer)));
  const auto atCaller = next<net::Connected>(caller, answerer);
  REQUIRE(atCaller);
  CHECK(atCaller->weCalled);
  CHECK(atCaller->other == answererKey.open);
  const auto atAnswerer = next<net::Connected>(answerer, caller);
  REQUIRE(atAnswerer);
  CHECK(atAnswerer->transcript == atCaller->transcript);
}

TEST_CASE("a link moves to another address without a break") {
  auto caller = makeEndpoint();
  auto answerer = makeEndpoint();
  const auto id = caller.call(here("127.0.0.1", answerer));
  const auto connected = next<net::Connected>(answerer, caller);
  REQUIRE(connected);

  caller.moveTo(id, here("::1", answerer));
  caller.link(id)->send(net::Stream::control, net::Bytes(10));
  CHECK(next<net::Received>(answerer, caller));
  // The answer goes to the new address.
  answerer.link(connected->id)->send(net::Stream::control, net::Bytes(10));
  CHECK(next<net::Received>(caller, answerer));
}

TEST_CASE("computers on the same network find each other") {
  const auto key = net::makeKeyPair();
  auto looking = makeEndpoint();
  auto waiting = makeEndpoint(key);

  // Not before it wants to be found.
  if (!looking.look(waiting.port())) {
    MESSAGE("no network here can do this");
    return;
  }
  static_cast<void>(waiting.run(Clock::now() + 50ms));
  CHECK(!looking.run(Clock::now() + 50ms));

  waiting.beFoundAs("Desk");
  // A question can get lost, so kapc asks again and again too.
  std::optional<net::Found> found;
  for (int time = 0; time < 5 && !found; ++time) {
    looking.look(waiting.port());
    found = next<net::Found>(looking, waiting);
  }
  REQUIRE(found);
  CHECK(found->name == "Desk");
  CHECK(found->key == key.open);
  static_cast<void>(looking.call(found->address));
  CHECK(next<net::Connected>(looking, waiting));
}

TEST_CASE("strangers' packets do nothing") {
  auto endpoint = makeEndpoint();
  auto stranger = net::Socket::open(0);
  REQUIRE(stranger);
  const auto to = here("::1", endpoint);
  for (std::size_t size = 0; size < 300; ++size) {
    for (int kind = 0; kind < 4; ++kind) {
      net::Bytes packet(size);
      net::fillRandom(packet);
      if (!packet.empty()) {
        packet[0] = static_cast<std::byte>(kind);
      }
      stranger->send(to, packet);
    }
  }
  CHECK(!endpoint.run(Clock::now() + 50ms));
}

TEST_CASE("another thread can end the wait") {
  auto endpoint = makeEndpoint();
  const auto start = Clock::now();
  std::thread waker{[&] {
    std::this_thread::sleep_for(20ms);
    endpoint.wake();
  }};
  CHECK(!endpoint.run(start + 10s));
  CHECK(Clock::now() - start < 5s);
  waker.join();
}

TEST_CASE("a socket that hears nothing starts anew on its port") {
  auto socket = net::Socket::open(0, 100ms);
  auto other = net::Socket::open(0);
  REQUIRE((socket && other));
  const auto port = socket->port();
  const auto nobody = net::lookUp("192.0.2.1", 9).front(); // Only there for examples.
  const auto to = net::lookUp("127.0.0.1", port).front();
  const auto run = [&](const std::chrono::milliseconds time, const auto& each) {
    for (const auto end = Clock::now() + time; Clock::now() < end;) {
      each();
      socket->wait(Clock::now() + 5ms);
      while (socket->receive()) {
      }
    }
  };
  // Silence is fine as long as it says nothing itself.
  run(300ms, [] {});
  CHECK(socket->restarts() == 0);
  // What it hears from this computer does not count, because that works when nothing else does.
  run(1s, [&] {
    socket->send(nobody, net::Bytes(1));
    other->send(to, net::Bytes(1));
  });
  CHECK(socket->restarts() >= 1);
  CHECK(socket->restarts() <= 4); // Less and less often.
  CHECK(socket->port() == port);

  bool isHeard = false;
  const auto end = Clock::now() + 2s;
  while (!isHeard && Clock::now() < end) {
    other->send(to, net::Bytes(3));
    socket->wait(Clock::now() + 20ms);
    while (const auto received = socket->receive()) {
      isHeard = isHeard || received->packet.size() == 3;
    }
  }
  CHECK(isHeard);
}
