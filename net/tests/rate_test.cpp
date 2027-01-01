#include "network.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <variant>
#include <vector>

using namespace std::chrono_literals;

namespace {

constexpr double perSecond(const double megabits) {
  return megabits * 1e6 / 8;
}

// Sends video at the rate the link asks for: 60 frames a second, with a much
// larger one now and then. Leaves frames out while the last one is not gone.
class Video {
public:
  explicit Video(Network& network) : network_{network}, next_{network.now()} {
    network.onStep = [this] {
      auto& link = network_.a().link;
      if (network_.now() < next_ || link.unsent(net::Stream::video) > 0) {
        return;
      }
      next_ = std::max(next_ + kFrameTime, network_.now());
      const double size = std::min(link.statistics().bytesPerSecond, mostPerSecond) *
                          std::chrono::duration<double>{kFrameTime}.count() *
                          (++frame_ % 60 == 0 ? 4 : 0.9) * busy;
      link.send(net::Stream::video, net::Bytes(static_cast<std::size_t>(size)));
    };
  }

  double busy{1}; // 0 is a still picture.
  double mostPerSecond{perSecond(500)};

private:
  static constexpr auto kFrameTime = 16'667us;

  Network& network_;
  net::Time next_;
  int frame_{};
};

struct Result {
  double arrived{}; // Share of what the network could carry.
  std::chrono::microseconds usualWait{};
  std::chrono::microseconds longWait{}; // 95 of 100 are shorter.
};

Result measure(Network& network, const std::chrono::milliseconds time) {
  auto& side = network.a();
  side.waits.clear();
  network.b().events.clear();
  network.run(time);
  std::size_t bytes = 0;
  for (const auto& event : network.b().events) {
    if (const auto* message = std::get_if<net::MessageReceived>(&event)) {
      bytes += message->message.size();
    }
  }
  std::ranges::sort(side.waits);
  Result result{
      .arrived = static_cast<double>(bytes) /
                 (network.options().bytesPerSecond * std::chrono::duration<double>{time}.count())};
  if (!side.waits.empty()) {
    result.usualWait = side.waits[side.waits.size() / 2];
    result.longWait = side.waits[side.waits.size() * 95 / 100];
  }
  if (std::getenv("KAPC_SHOW") != nullptr) {
    std::printf(
        "  used %3.0f%%  wait %5.1f ms  95%% %5.1f ms  rate %6.1f Mbps  lost %llu of %llu\n",
        result.arrived * 100, static_cast<double>(result.usualWait.count()) / 1000,
        static_cast<double>(result.longWait.count()) / 1000,
        side.link.statistics().bytesPerSecond * 8 / 1e6,
        static_cast<unsigned long long>(side.link.statistics().packetsLost),
        static_cast<unsigned long long>(side.link.statistics().packetsSent));
  }
  return result;
}

} // namespace

TEST_CASE("video uses most of a steady network without filling its queue") {
  for (const double megabits : {2.0, 10.0, 50.0, 200.0}) {
    CAPTURE(megabits);
    Network network{{.delay = 5ms, .bytesPerSecond = perSecond(megabits)}};
    Video video{network};
    // The faster it is, the longer this takes to simulate, and the sooner it is steady.
    const auto time = megabits > 100 ? 3s : 15s;
    measure(network, 3s);
    const auto result = measure(network, time);
    CHECK(result.arrived > 0.7);
    CHECK(result.usualWait < 20ms);
    // The large frame alone takes this long.
    CHECK(result.longWait < 4 * 17ms);
  }
}

TEST_CASE("Wi-Fi that delays and loses packets by itself is not mistaken for a full network") {
  Network network{{.delay = 3ms, .jitter = 12ms, .loss = 0.02, .bytesPerSecond = perSecond(80)}};
  Video video{network};
  measure(network, 5s);
  CHECK(measure(network, 20s).arrived > 0.6);
}

TEST_CASE("Wi-Fi that freezes is not mistaken for a full network") {
  // The first is how two laptops with a weak signal were measured.
  for (const auto& options : {NetworkOptions{.delay = 3ms,
                                             .jitter = 5ms,
                                             .bytesPerSecond = perSecond(18),
                                             .longestQueue = 1s,
                                             .freezeEvery = 170ms,
                                             .freezeFor = 60ms},
                              NetworkOptions{.delay = 3ms,
                                             .jitter = 5ms,
                                             .bytesPerSecond = perSecond(100),
                                             .longestQueue = 1s,
                                             .freezeEvery = 600ms,
                                             .freezeFor = 150ms}}) {
    Network network{options};
    Video video{network};
    measure(network, 5s);
    const auto result = measure(network, 20s);
    // Of what is left between the freezes.
    const auto open = 1 - static_cast<double>(options.freezeFor.count()) /
                              static_cast<double>(options.freezeEvery.count());
    CHECK(result.arrived / open > 0.5);
    CHECK(result.usualWait < 50ms);
  }
}

TEST_CASE("a pause with losses is not the speed of the network") {
  // What a weak Wi-Fi did between two Macs. Most packets of a moment are lost, and few
  // arrive in it.
  Network network{{.delay = 5ms, .bytesPerSecond = perSecond(100), .longestQueue = 30ms}};
  Video video{network};
  measure(network, 5s);
  for (int pause = 0; pause < 3; ++pause) {
    network.options().loss = 0.8;
    network.options().bytesPerSecond = perSecond(2);
    network.run(150ms);
    network.options().loss = 0;
    network.options().bytesPerSecond = perSecond(100);
    network.run(1s);
    CHECK(network.a().link.statistics().bytesPerSecond > perSecond(15));
    network.run(2s);
  }
  CHECK(measure(network, 5s).arrived > 0.6);
}

// One run says little, because a byte more in a packet changes which of them meet a pause.
TEST_CASE("Wi-Fi as it was measured carries most of what it can") {
  double arrived = 0;
  constexpr std::array kMegabits{5.0, 10.0, 20.0, 30.0, 40.0, 50.0};
  for (const double megabits : kMegabits) {
    CAPTURE(megabits);
    Network network{{.delay = 15ms,
                     .bytesPerSecond = perSecond(megabits),
                     .longestQueue = 100ms,
                     .likeWifi = true}};
    Video video{network};
    measure(network, 5s);
    const auto result = measure(network, 40s);
    arrived += result.arrived / kMegabits.size();
    CHECK(result.arrived > 0.5);
    CHECK(result.usualWait < 20ms);
    CHECK(result.longWait < 80ms);
  }
  CHECK(arrived > 0.62);
}

TEST_CASE("the way to a far Wi-Fi carries most of what it can") {
  // Its delay changes all the time by more than a full queue adds elsewhere.
  double arrived = 0;
  std::chrono::microseconds wait{};
  constexpr std::array kMegabits{3.0, 5.0, 10.0, 20.0, 30.0, 40.0};
  for (const double megabits : kMegabits) {
    CAPTURE(megabits);
    Network network{{.delay = 36ms,
                     .bytesPerSecond = perSecond(megabits),
                     .longestQueue = 1s,
                     .likeFar = true}};
    Video video{network};
    measure(network, 10s);
    const auto result = measure(network, 40s);
    arrived += result.arrived / kMegabits.size();
    wait += result.usualWait / kMegabits.size();
    CHECK(result.longWait < 250ms);
  }
  CHECK(arrived > 0.65);
  CHECK(wait < 80ms);
}

TEST_CASE("a queue is noticed also when everything arrives in bunches") {
  // A busy Wi-Fi collects packets and lets them go together.
  Network network{{.delay = 5ms,
                   .bytesPerSecond = perSecond(40),
                   .longestQueue = 1s,
                   .freezeEvery = 90ms,
                   .freezeFor = 45ms}};
  Video video{network};
  measure(network, 5s);
  const auto result = measure(network, 20s);
  // It is open for half of the time. Either most of that is used, and packets wait for the next
  // time, or half of it, and they hardly wait. Which one is chance, because it stops so regularly.
  CHECK(result.arrived > 0.2);
  CHECK(result.usualWait < 60ms);
}

TEST_CASE("few packets are lost when queues are too short to notice them") {
  // macOS drops what waits for long to go out over Wi-Fi.
  for (const double megabits : {20.0, 200.0}) {
    CAPTURE(megabits);
    Network network{
        {.delay = 3ms, .jitter = 5ms, .bytesPerSecond = perSecond(megabits), .longestQueue = 12ms}};
    Video video{network};
    measure(network, 3s);
    const auto before = network.a().link.statistics();
    const auto result = measure(network, megabits > 100 ? 5s : 20s);
    const auto after = network.a().link.statistics();
    const auto lost = static_cast<double>(after.packetsLost - before.packetsLost) /
                      static_cast<double>(after.packetsSent - before.packetsSent);
    CHECK(lost < 0.06);
    CHECK(result.arrived > 0.5);
  }
}

TEST_CASE("video gets its part of a network on which someone copies a file") {
  // Much depends on when the file begins, so one run says little.
  constexpr int kRuns = 4;
  for (const double megabits : {10.0, 40.0}) {
    CAPTURE(megabits);
    double arrived = 0;
    for (int run = 0; run < kRuns; ++run) {
      CAPTURE(run);
      Network network{{.delay = 5ms, .bytesPerSecond = perSecond(megabits), .longestQueue = 100ms}};
      Video video{network};
      measure(network, 5s + run * 137ms);
      network.options().isShared = true;
      measure(network, 5s);
      arrived += measure(network, 15s).arrived / kRuns;
      // And the queue is short again soon after that.
      network.options().isShared = false;
      measure(network, 15s);
      const auto result = measure(network, 5s);
      CHECK(result.arrived > 0.6);
      CHECK(result.usualWait < 20ms);
    }
    CHECK(arrived > 0.25);
  }
}

TEST_CASE("a small video keeps its room when someone begins to copy a file") {
  for (const auto queue : {100ms, 300ms, 600ms}) {
    CAPTURE(queue.count());
    Network network{{.delay = 10ms, .bytesPerSecond = perSecond(10), .longestQueue = queue}};
    Video video{network};
    measure(network, 5s);
    video.mostPerSecond = perSecond(3);
    measure(network, 5s);
    network.options().isShared = true;
    CHECK(measure(network, 20s).arrived > 0.25);
  }
}

TEST_CASE("a small video notices when the network gets too slow for it") {
  Network network{{.delay = 10ms, .bytesPerSecond = perSecond(50), .longestQueue = 1s}};
  Video video{network};
  measure(network, 5s);
  video.mostPerSecond = perSecond(3);
  measure(network, 5s);
  network.options().bytesPerSecond = perSecond(1.5);
  measure(network, 2s);
  CHECK(measure(network, 3s).usualWait < 100ms);
  const auto result = measure(network, 10s);
  CHECK(result.arrived > 0.5);
  CHECK(result.usualWait < 50ms);
}

TEST_CASE("a sudden drop is followed within a second") {
  Network network{{.delay = 10ms, .bytesPerSecond = perSecond(50), .longestQueue = 1s}};
  Video video{network};
  measure(network, 5s);
  network.options().bytesPerSecond = perSecond(6);
  measure(network, 1s);
  const auto result = measure(network, 5s);
  CHECK(result.arrived > 0.5);
  CHECK(result.usualWait < 25ms);
}

TEST_CASE("new room is found again") {
  Network network{{.delay = 10ms, .bytesPerSecond = perSecond(5)}};
  Video video{network};
  measure(network, 5s);
  network.options().bytesPerSecond = perSecond(60);
  measure(network, 5s);
  CHECK(measure(network, 5s).arrived > 0.6);
}

TEST_CASE("a bad moment does not make a restless Wi-Fi slow for good") {
  // The few packets of a slow connection say little about a network that delays each of them
  // differently, so it is easy to mistake that for a queue, and to stay slow.
  constexpr int kRuns = 4;
  double arrived = 0;
  for (int run = 0; run < kRuns; ++run) {
    Network network{
        {.delay = 5ms, .jitter = 60ms, .bytesPerSecond = perSecond(5), .longestQueue = 300ms},
        static_cast<std::uint64_t>(run)};
    Video video{network};
    measure(network, 5s);
    network.options().bytesPerSecond = perSecond(0.3);
    measure(network, 5s);
    network.options().bytesPerSecond = perSecond(5);
    measure(network, 5s);
    arrived += measure(network, 15s).arrived / kRuns;
  }
  CHECK(arrived > 0.45); // It was 0.18.
}

TEST_CASE("Wi-Fi is fast again within seconds after a bad moment") {
  constexpr int kRuns = 4;
  double arrived = 0;
  for (int run = 0; run < kRuns; ++run) {
    Network network{
        {.delay = 15ms, .bytesPerSecond = perSecond(20), .longestQueue = 100ms, .likeWifi = true},
        static_cast<std::uint64_t>(run)};
    Video video{network};
    measure(network, 5s + run * 137ms);
    network.options().bytesPerSecond = perSecond(0.3);
    measure(network, 5s);
    network.options().bytesPerSecond = perSecond(20);
    arrived += measure(network, 5s).arrived / kRuns;
  }
  CHECK(arrived > 0.2); // It was 0.09 before there were trials.
}

TEST_CASE("new room is found also by an encoder that uses only half of the rate") {
  Network network{{.delay = 10ms, .bytesPerSecond = perSecond(5)}};
  Video video{network};
  video.busy = 0.55;
  measure(network, 5s);
  network.options().bytesPerSecond = perSecond(60);
  measure(network, 10s);
  CHECK(network.a().link.statistics().bytesPerSecond > perSecond(40));
}

TEST_CASE("a still picture does not change the rate") {
  Network network{{.delay = 5ms,
                   .jitter = 3ms,
                   .bytesPerSecond = perSecond(100),
                   .freezeEvery = 700ms,
                   .freezeFor = 60ms}};
  Video video{network};
  measure(network, 5s);
  const auto before = network.a().link.statistics().bytesPerSecond;
  video.busy = 0.001;
  measure(network, 60s);
  CHECK(network.a().link.statistics().bytesPerSecond > before * 0.95);
  // So the first frames after it are as good as before.
  video.busy = 1;
  CHECK(measure(network, 1s).arrived > 0.5);
}

TEST_CASE("a picture begins well after a bad moment that nobody saw") {
  Network network{{.delay = 5ms, .bytesPerSecond = perSecond(0.3), .longestQueue = 100ms}};
  auto& link = network.a().link;
  link.send(net::Stream::bulk, net::Bytes(1'000'000));
  network.run(40s);
  network.options().bytesPerSecond = perSecond(80);
  network.run(10s);
  REQUIRE(link.statistics().bytesPerSecond < perSecond(2));
  link.beginToShow(network.now());
  CHECK(link.statistics().bytesPerSecond > perSecond(4));

  // But whoever looks at one already, and for example wants another size, learns nothing new.
  Video video{network};
  network.options().bytesPerSecond = perSecond(0.5);
  measure(network, 10s);
  const auto slow = link.statistics().bytesPerSecond;
  link.beginToShow(network.now());
  CHECK(link.statistics().bytesPerSecond == slow);
}

TEST_CASE("a small picture gets large again although it uses little") {
  // A desktop that hardly changes needs a tenth of what a slow connection has. So nothing ever
  // asked for more, and the picture stayed small on a fast network.
  constexpr int kRuns = 12;
  for (int run = 0; run < kRuns; ++run) {
    CAPTURE(run);
    Network network{{.delay = 5ms,
                     .bytesPerSecond = perSecond(80),
                     .longestQueue = 100ms,
                     .likeWifi = true,
                     .startsAt = run * 1370ms},
                    static_cast<std::uint64_t>(run)};
    Video video{network};
    network.options().bytesPerSecond = perSecond(0.3);
    measure(network, 5s);
    network.options().bytesPerSecond = perSecond(80);
    video.busy = 0.1;
    measure(network, 8s);
    // Below this the app says that the connection is slow. It was 0.6 for good.
    CHECK(network.a().link.statistics().bytesPerSecond > perSecond(2));
  }
}

TEST_CASE("packets that overtake each other are not taken for lost") {
  Network network{{.delay = 5ms, .jitter = 20ms, .bytesPerSecond = perSecond(20)}};
  Video video{network};
  measure(network, 5s);
  const auto before = network.a().link.statistics();
  measure(network, 20s);
  const auto after = network.a().link.statistics();
  CHECK(after.packetsLost - before.packetsLost < (after.packetsSent - before.packetsSent) / 200);
}

TEST_CASE("the mouse does not stop for a lost packet") {
  Network network{{.delay = 10ms, .loss = 0.05}};
  std::vector<net::Time> sent;
  std::vector<std::chrono::microseconds> times;
  auto moveAt = network.now();
  network.onStep = [&] {
    if (network.now() >= moveAt) {
      moveAt += 8ms;
      sent.push_back(network.now());
      network.a().link.send(net::Stream::input, net::Bytes(30));
    }
    for (; times.size() < network.b().events.size();) {
      times.push_back(std::chrono::duration_cast<std::chrono::microseconds>(network.now() -
                                                                            sent[times.size()]));
    }
  };
  network.run(20s);
  REQUIRE(times.size() > 2000);
  std::ranges::sort(times);
  CHECK(times[times.size() * 99 / 100] < 30ms);
}

TEST_CASE("the mouse stays quick while video fills the network") {
  Network network{{.delay = 5ms, .bytesPerSecond = perSecond(20)}};
  Video video{network};
  network.run(5s);
  std::vector<std::chrono::microseconds> times;
  for (int move = 0; move < 100; ++move) {
    network.b().events.clear();
    const auto start = network.now();
    network.a().link.send(net::Stream::input, net::Bytes(30));
    REQUIRE(network.runUntil(
        [&] {
          return std::ranges::any_of(network.b().events, [](const auto& event) {
            return std::holds_alternative<net::MessageReceived>(event);
          });
        },
        1s));
    times.push_back(std::chrono::duration_cast<std::chrono::microseconds>(network.now() - start));
    network.run(17ms);
  }
  std::ranges::sort(times);
  CHECK(times[50] < 20ms);
  CHECK(times[95] < 60ms);
}
