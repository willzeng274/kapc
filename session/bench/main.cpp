// Measures how long a change on a screen takes to be ready to show on another
// computer.
//
//   session_bench watch
//   session_bench show <host> [width height]

#include <net/endpoint.hpp>
#include <session/screen_host.hpp>
#include <session/screen_viewer.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace std::chrono_literals;
using net::Clock;
using net::Stream;

constexpr std::uint16_t kPort = 48632;
constexpr int kPictures = 120;
constexpr auto kFrameTime = 16'667us;
constexpr auto kTestTime = 10s;
constexpr auto kPatience = 5s;
constexpr auto kFindingTheRate = 1s;

net::Endpoint open(const std::uint16_t port) {
  auto socket = net::Socket::open(port);
  if (!socket) {
    std::cerr << "port " << port << " is in use\n";
    std::exit(EXIT_FAILURE);
  }
  return net::Endpoint{std::move(*socket), net::makeKeyPair()};
}

// Text that scrolls in a part of the screen, as in an editor.
video::Picture page(const video::Size size, const int number) {
  constexpr int kLine = 32;
  constexpr int kLetter = 14;
  std::vector<std::uint32_t> pixels;
  pixels.reserve(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height));
  for (int y = 0; y < size.height; ++y) {
    for (int x = 0; x < size.width; ++x) {
      const bool scrolls = x > size.width / 2;
      const int line = (y + (scrolls ? number * 4 : 0)) / kLine;
      const int row = (y + (scrolls ? number * 4 : 0)) % kLine;
      const auto letter = static_cast<unsigned>(line * 7919 + x / kLetter) * 2654435761U;
      const int stroke = (x % kLetter) / 3 + row / 4 * 5;
      const bool ink = row < 20 && x % kLetter < 11 && (letter >> (stroke % 25) & 1) != 0;
      pixels.push_back(ink ? 0xFF202428 : 0xFFFFFFFF);
    }
  }
  return video::fromPixels(pixels, size);
}

// Sends back the delay that the other side measured, once for each picture.
void watch() {
  auto endpoint = open(kPort);
  std::atomic<int> shown{};
  net::LinkId id{};
  session::ScreenViewer viewer{[&] { endpoint.wake(); }, [&](const video::Picture&) { ++shown; }};
  for (;;) {
    const auto event = endpoint.run(Clock::now() + 1h);
    if (const auto* connected = event ? std::get_if<net::Connected>(&*event) : nullptr) {
      id = connected->id;
      viewer.watch({}, *endpoint.link(id));
    }
    auto* const link = endpoint.link(id);
    if (link == nullptr) {
      continue;
    }
    if (const auto* received = event ? std::get_if<net::Received>(&*event) : nullptr) {
      if (const auto* message = std::get_if<net::MessageReceived>(&received->event)) {
        viewer.on(message->stream, message->message, Clock::now());
      }
    }
    viewer.update(*link);
    for (auto count = shown.exchange(0); count > 0; --count) {
      const auto delay = viewer.statistics(Clock::now()).delay.count();
      link->send(Stream::input, std::as_bytes(std::span{&delay, 1}));
    }
  }
}

int show(const std::string& host, const video::Size size) {
  auto endpoint = open(0);
  const auto addresses = net::lookUp(host, kPort);
  if (addresses.empty()) {
    std::cerr << host << " is not known\n";
    return EXIT_FAILURE;
  }
  const auto id = endpoint.call(addresses.front());
  const auto connected = endpoint.run(Clock::now() + kPatience);
  if (!connected || !std::holds_alternative<net::Connected>(*connected)) {
    std::cerr << host << " does not answer\n";
    return EXIT_FAILURE;
  }
  std::vector<video::Picture> pictures;
  for (int number = 0; number < kPictures; ++number) {
    pictures.push_back(page(size, number));
  }
  video::Capture::OnPicture give;
  session::ScreenHost screenHost{[&] { endpoint.wake(); },
                                 [&](const auto&, video::Capture::OnPicture onPicture) {
                                   give = std::move(onPicture);
                                   return nullptr;
                                 }};
  std::vector<double> delays;
  int number = 0;
  std::optional<Clock::time_point> start;
  auto next = Clock::now();
  while (!start || Clock::now() < *start + kTestTime) {
    auto* const link = endpoint.link(id);
    if (link == nullptr) {
      std::cerr << "the link broke\n";
      return EXIT_FAILURE;
    }
    auto until = screenHost.update(*link, Clock::now());
    if (give && Clock::now() >= next) {
      start = start.value_or(next);
      next = std::max(next + kFrameTime, Clock::now());
      give(pictures[static_cast<std::size_t>(number++ % kPictures)]);
    }
    until = std::min(until, give ? next : Clock::now() + kPatience);
    const auto event = endpoint.run(until);
    const auto* received = event ? std::get_if<net::Received>(&*event) : nullptr;
    const auto* message =
        received == nullptr ? nullptr : std::get_if<net::MessageReceived>(&received->event);
    if (message == nullptr) {
      continue;
    }
    if (message->stream != Stream::input) {
      screenHost.on(message->message, *endpoint.link(id), Clock::now());
      continue;
    }
    std::chrono::microseconds::rep delay{};
    std::memcpy(&delay, message->message.data(), sizeof(delay));
    if (Clock::now() - *start > kFindingTheRate) {
      delays.push_back(static_cast<double>(delay) / 1000);
    }
  }
  if (delays.empty()) {
    std::cerr << "nothing arrived\n";
    return EXIT_FAILURE;
  }
  std::ranges::sort(delays);
  const auto at = [&](const std::size_t percent) {
    return delays[(delays.size() - 1) * percent / 100];
  };
  const auto statistics = endpoint.link(id)->statistics();
  std::printf("| %d x %d | %.0f | %.1f | %.1f | %.1f | %.1f |\n", size.width, size.height,
              static_cast<double>(delays.size()) /
                  std::chrono::duration<double>{kTestTime - kFindingTheRate}.count(),
              at(50), at(95), at(99), statistics.bytesPerSecond * 8 / 1e6);
  return EXIT_SUCCESS;
}

} // namespace

int main(const int count, char** arguments) {
  const std::string what = count > 1 ? arguments[1] : "";
  if (what == "watch" && count == 2) {
    watch();
  }
  if (what == "show" && (count == 3 || count == 5)) {
    std::printf("| Size | Pictures a second | Delay, usual (ms) | 95%% | 99%% | Rate (Mbps) |\n");
    std::printf("| --- | ---: | ---: | ---: | ---: | ---: |\n");
    const auto size = count == 5 ? video::Size{std::atoi(arguments[3]), std::atoi(arguments[4])}
                                 : video::Size{1920, 1080};
    return show(arguments[2], size);
  }
  std::cerr << "usage: session_bench watch\n       session_bench show <host> [width height]\n";
  return EXIT_FAILURE;
}
