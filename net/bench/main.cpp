// Measures a real network between two computers.
//
//   net_bench answer
//   net_bench call <host>

#include <net/endpoint.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace {

using namespace std::chrono_literals;
using net::Clock;
using net::Stream;

constexpr std::uint16_t kPort = 48631;
constexpr auto kTestTime = 10s;
constexpr auto kFrameTime = 16'667us; // 60 frames a second
constexpr auto kMoveTime = 8ms;       // Most USB mice report 125 times a second.
constexpr double kVideoShare = 0.9;   // Of the rate, so that the mouse has room.
constexpr auto kPatience = 5s;        // For an answer.

double processorSeconds() {
#ifdef _WIN32
  return 0;
#else
  rusage usage{};
  getrusage(RUSAGE_SELF, &usage);
  const auto seconds = [](const timeval& time) {
    return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) / 1e6;
  };
  return seconds(usage.ru_utime) + seconds(usage.ru_stime);
#endif
}

net::Endpoint open(const std::uint16_t port) {
  auto socket = net::Socket::open(port);
  if (!socket) {
    std::cerr << "port " << port << " is in use\n";
    std::exit(EXIT_FAILURE);
  }
  return net::Endpoint{std::move(*socket), net::makeKeyPair()};
}

// Sends every input message back, and says how many bytes of video arrived.
void answer() {
  auto endpoint = open(kPort);
  std::uint64_t received = 0;
  for (;;) {
    const auto event = endpoint.run(Clock::now() + 1h);
    if (event && std::holds_alternative<net::Closed>(*event)) {
      std::cout << "closed, " << processorSeconds() << " s of processor time so far\n";
    }
    const auto* inside = event ? std::get_if<net::Received>(&*event) : nullptr;
    if (inside == nullptr) {
      continue;
    }
    auto* link = endpoint.link(inside->id);
    if (link == nullptr) {
      continue;
    }
    if (const auto* datagram = std::get_if<net::DatagramReceived>(&inside->event)) {
      received += datagram->data.size();
    } else if (const auto* message = std::get_if<net::MessageReceived>(&inside->event)) {
      if (message->stream == Stream::input) {
        link->send(Stream::input, message->message);
      } else {
        link->send(Stream::control, std::as_bytes(std::span{&received, 1}));
        received = 0;
      }
    }
  }
}

struct Result {
  double megabits{};
  std::vector<double> roundTrips; // In milliseconds.
  double processor{};
};

// Video at the rate the link asks for, or none, with a mouse movement every kMoveTime.
Result measure(net::Endpoint& endpoint, const net::LinkId id, const bool withVideo) {
  const net::Bytes full(net::Link::largestDatagram());
  Result result;
  const auto start = Clock::now();
  const auto processor = processorSeconds();
  auto nextFrame = start;
  auto nextMove = start;
  std::uint64_t received = 0;
  bool asked = false;
  while (received == 0) {
    const auto now = Clock::now();
    auto* const link = endpoint.link(id);
    if (link == nullptr || now >= start + kTestTime + kPatience) {
      break;
    }
    if (now < start + kTestTime) {
      while (now >= nextFrame) {
        nextFrame += kFrameTime;
        if (withVideo) {
          const auto size = link->statistics().bytesPerSecond *
                            std::chrono::duration<double>{kFrameTime}.count() * kVideoShare;
          for (double left = size; left > 0; left -= static_cast<double>(full.size())) {
            link->sendDatagram(0, full);
          }
        }
      }
      while (now >= nextMove) {
        nextMove += kMoveTime;
        const auto time = now.time_since_epoch().count();
        link->send(Stream::input, std::as_bytes(std::span{&time, 1}));
      }
    } else if (!asked) {
      asked = true;
      link->send(Stream::control, full);
    }
    const auto event = endpoint.run(std::min(nextFrame, nextMove));
    const auto* inside = event ? std::get_if<net::Received>(&*event) : nullptr;
    const auto* message =
        inside == nullptr ? nullptr : std::get_if<net::MessageReceived>(&inside->event);
    if (message == nullptr) {
      continue;
    }
    if (message->stream == Stream::input) {
      Clock::rep sent{};
      std::memcpy(&sent, message->message.data(), sizeof(sent));
      const std::chrono::duration<double, std::milli> trip =
          Clock::now().time_since_epoch() - Clock::duration{sent};
      result.roundTrips.push_back(trip.count());
    } else {
      std::memcpy(&received, message->message.data(), sizeof(received));
      received = std::max<std::uint64_t>(received, 1);
    }
  }
  const auto seconds = std::chrono::duration<double>{kTestTime}.count();
  result.megabits = static_cast<double>(received) * 8 / 1e6 / seconds;
  result.processor = (processorSeconds() - processor) / seconds;
  std::ranges::sort(result.roundTrips);
  return result;
}

int call(const std::string& host) {
  auto endpoint = open(0);
  const auto addresses = net::lookUp(host, kPort);
  if (addresses.empty()) {
    std::cerr << host << " is not known\n";
    return EXIT_FAILURE;
  }
  const auto id = endpoint.call(addresses.front());
  const auto event = endpoint.run(Clock::now() + kPatience);
  if (!event || !std::holds_alternative<net::Connected>(*event)) {
    std::cerr << net::toString(addresses.front()) << " does not answer\n";
    return EXIT_FAILURE;
  }
  std::printf("%s\n", net::toString(addresses.front()).c_str());
  std::printf("| | Mbps | Mouse, usual (ms) | 95%% | 99%% | Processor |\n");
  std::printf("| --- | ---: | ---: | ---: | ---: | ---: |\n");
  for (const bool withVideo : {false, true}) {
    const auto result = measure(endpoint, id, withVideo);
    const auto at = [&](const std::size_t percent) {
      return result.roundTrips.empty()
                 ? 0.0
                 : result.roundTrips[(result.roundTrips.size() - 1) * percent / 100];
    };
    std::printf("| %s | %.1f | %.1f | %.1f | %.1f | %.1f%% |\n",
                withVideo ? "With video" : "Only the mouse", result.megabits, at(50), at(95),
                at(99), result.processor * 100);
  }
  if (endpoint.link(id) == nullptr) {
    std::cerr << "the link broke\n";
    return EXIT_FAILURE;
  }
  const auto statistics = endpoint.link(id)->statistics();
  std::printf("lost %llu of %llu packets\n",
              static_cast<unsigned long long>(statistics.packetsLost),
              static_cast<unsigned long long>(statistics.packetsSent));
  endpoint.close(id);
  static_cast<void>(endpoint.run(Clock::now() + 200ms));
  return EXIT_SUCCESS;
}

} // namespace

int main(const int count, char** arguments) {
  const std::string what = count > 1 ? arguments[1] : "";
  if (what == "answer" && count == 2) {
    answer();
  }
  if (what == "call" && count == 3) {
    return call(arguments[2]);
  }
  std::cerr << "usage: net_bench answer\n       net_bench call <host>\n";
  return EXIT_FAILURE;
}
