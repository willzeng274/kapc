#pragma once

#include <net/endpoint.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <optional>
#include <variant>

// Two computers with a connection between them.
class Connected {
public:
  struct Side {
    net::Endpoint endpoint;
    net::LinkId id{};
    std::function<void(const net::MessageReceived&)> onMessage{};
    std::function<void(const net::Bytes&)> onDatagram{};
    // Returns when to call it again.
    std::function<net::Time(net::Time)> update{[](net::Time) { return net::Time::max(); }};

    net::Link& link() { return *endpoint.link(id); }
  };

  Connected() {
    const auto addresses = net::lookUp("127.0.0.1", b.endpoint.port());
    a.id = a.endpoint.call(addresses.at(0));
    REQUIRE(runUntil([&] { return a.endpoint.link(a.id) != nullptr && b.id != 0; }));
  }

  // False if it did not happen within some seconds.
  bool runUntil(const std::function<bool()>& happened) {
    return runUntil(happened, std::chrono::seconds{10});
  }
  void runFor(const std::chrono::milliseconds time) {
    runUntil([] { return false; }, time);
  }

  Side a{open()};
  Side b{open()};

private:
  bool runUntil(const std::function<bool()>& happened, const std::chrono::milliseconds patience) {
    for (const auto end = net::Clock::now() + patience; net::Clock::now() < end;) {
      if (happened()) {
        return true;
      }
      run(a);
      run(b);
    }
    return false;
  }

  static net::Endpoint open() {
    auto socket = net::Socket::open(0);
    REQUIRE(socket);
    return net::Endpoint{std::move(*socket), net::makeKeyPair()};
  }

  static void run(Side& side) {
    auto until = net::Clock::now() + std::chrono::milliseconds{1};
    if (side.endpoint.link(side.id) != nullptr) {
      until = std::min(until, side.update(net::Clock::now()));
    }
    const auto event = side.endpoint.run(until);
    if (!event) {
      return;
    }
    if (const auto* connected = std::get_if<net::Connected>(&*event)) {
      side.id = connected->id;
    } else if (const auto* received = std::get_if<net::Received>(&*event)) {
      if (const auto* message = std::get_if<net::MessageReceived>(&received->event)) {
        side.onMessage(*message);
      } else {
        side.onDatagram(std::get<net::DatagramReceived>(received->event).data);
      }
    }
  }
};
