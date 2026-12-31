// How well a connection works on different networks, for tools/constants.py. Nothing here is real,
// so minutes pass in a moment, and the same seed always gives the same result. Each line has a
// case, what was measured, the value, and whether less or more of it is better.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "../tests/network.hpp"
#include "../tests/world.hpp"

#include <net/endpoint.hpp>
#include <net/relay_wire.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

using namespace std::chrono_literals;

namespace {

using Milliseconds = std::chrono::milliseconds;
using Seconds = std::chrono::duration<double>;

constexpr double perSecond(const double megabits) {
  return megabits * 1e6 / 8;
}

double at(std::vector<double> values, const double part) {
  if (values.empty()) {
    return 0;
  }
  std::ranges::sort(values);
  return values[static_cast<std::size_t>(part * static_cast<double>(values.size() - 1))];
}

struct Value {
  std::string what;
  double value{};
  const char* better;
};
using Values = std::vector<Value>;

// Video as fast as the link says, and a move of the mouse every 8 ms.
class Both {
public:
  explicit Both(Network& network) : network_{network}, video_{network.now()}, mouse_{video_} {
    network.onStep = [this] { step(); };
  }

  Values measure(const Milliseconds time, const std::string& when = {}) {
    network_.a().waits.clear();
    network_.b().events.clear();
    sent_.clear();
    std::vector<double> late;
    std::size_t bytes = 0;
    std::size_t read = 0;
    for (const auto end = network_.now() + time; network_.now() < end;) {
      network_.run(1ms);
      auto& events = network_.b().events;
      for (; read < events.size(); ++read) {
        if (const auto* const message = std::get_if<net::MessageReceived>(&events[read])) {
          if (message->stream == net::Stream::video) {
            bytes += message->message.size();
          } else if (!sent_.empty()) {
            late.push_back(Seconds{network_.now() - sent_.front()}.count() * 1000);
            sent_.erase(sent_.begin());
          }
        }
      }
    }
    const double most = network_.options().bytesPerSecond * Seconds{time}.count();
    return {{when + "used %", 100 * static_cast<double>(bytes) / most, "more"},
            {when + "mouse ms", at(late, 0.5), "less"},
            {when + "mouse 95% ms", at(late, 0.95), "less"}};
  }

  double mostPerSecond{perSecond(500)};

private:
  void step() {
    auto& link = network_.a().link;
    if (network_.now() >= mouse_) {
      constexpr std::size_t kMove = 30;
      mouse_ += 8ms;
      link.send(net::Stream::input, net::Bytes(kMove));
      sent_.push_back(network_.now());
    }
    if (network_.now() < video_ || link.unsent(net::Stream::video) > 0) {
      return;
    }
    constexpr auto kFrameTime = 16'667us;
    video_ = std::max(video_ + kFrameTime, network_.now());
    const double size = std::min(link.statistics().bytesPerSecond, mostPerSecond) *
                        Seconds{kFrameTime}.count() * (++frame_ % 60 == 0 ? 4 : 0.9);
    link.send(net::Stream::video, net::Bytes(static_cast<std::size_t>(size)));
  }

  Network& network_;
  net::Time video_;
  net::Time mouse_;
  int frame_{};
  std::vector<net::Time> sent_; // Moves that did not arrive yet. They arrive in order.
};

void add(Values& all, Values more) {
  std::ranges::move(more, std::back_inserter(all));
}

// One like it, a bit faster or slower and nearer or further. Otherwise a number could fit the one
// network that is tried, and not the others.
NetworkOptions similar(NetworkOptions options, const std::uint64_t seed) {
  constexpr double kDifferent = 0.2;
  std::mt19937_64 random{seed};
  std::uniform_real_distribution<double> part{1 - kDifferent, 1 + kDifferent};
  std::uniform_int_distribution<int> start{0, 60'000};
  options.bytesPerSecond *= part(random);
  options.delay =
      std::chrono::duration_cast<std::chrono::microseconds>(options.delay * part(random));
  options.startsAt = Milliseconds{start(random)};
  return options;
}

// From the start, and once it is steady.
Values steady(const NetworkOptions& options, const std::uint64_t seed) {
  Network network{similar(options, seed), seed};
  Both both{network};
  auto values = both.measure(2s, "first 2 s ");
  both.measure(3s);
  add(values, both.measure(20s));
  return values;
}

// After some seconds in which it carried hardly anything.
Values badMoment(const NetworkOptions& options, const std::uint64_t seed) {
  Network network{similar(options, seed), seed};
  Both both{network};
  both.measure(5s);
  const double usual = network.options().bytesPerSecond;
  network.options().bytesPerSecond = perSecond(0.3);
  auto values = both.measure(5s, "meanwhile ");
  values.erase(values.begin()); // How much of next to nothing says nothing.
  network.options().bytesPerSecond = usual;
  add(values, both.measure(5s, "5 s after "));
  add(values, both.measure(15s, "later "));
  return values;
}

// Someone copies a file on the same network. The video needs no more than most, if it is given.
Values shared(const NetworkOptions& options, const double most, const std::uint64_t seed) {
  Network network{similar(options, seed), seed};
  Both both{network};
  both.measure(5s);
  both.mostPerSecond = most;
  both.measure(3s);
  network.options().isShared = true;
  auto values = both.measure(25s);
  network.options().isShared = false;
  add(values, both.measure(10s, "after "));
  return values;
}

// Two computers behind routers, which begin at a relay.
Values ways(const NetworkOptions& options, const std::uint64_t seed) {
  World world{seed};
  world.options = similar(options, seed);
  struct Computer {
    World::Host host{};
    std::unique_ptr<net::Endpoint> endpoint{};
    net::LinkId id{};
    std::optional<net::Address> at{};
    net::Time heardAt{};
    int moves{};
  };
  Computer one;
  Computer other;
  std::size_t home = 1;
  for (auto* const each : {&one, &other}) {
    each->host = world.add();
    world.moveIn(each->host, home++);
    each->endpoint = std::make_unique<net::Endpoint>(world.plug(each->host), net::makeKeyPair());
    world.start(each->host, [&world, each] {
      each->endpoint->setOutside(net::Wire::Outside::look);
      const auto event = each->endpoint->run(world.now() + 50ms);
      if (!event) {
        return;
      }
      if (const auto* const connected = std::get_if<net::Connected>(&*event)) {
        each->id = connected->id;
        each->at = connected->address;
      } else if (const auto* const moved = std::get_if<net::Moved>(&*event)) {
        each->at = moved->address;
        ++each->moves;
      } else if (std::holds_alternative<net::Received>(*event)) {
        each->heardAt = world.now();
      }
    });
  }
  const auto milliseconds = [](const auto time) { return Seconds{time}.count() * 1000; };
  const auto isDirect = [&] {
    return one.at && other.at && !net::isAtRelay(*one.at) && !net::isAtRelay(*other.at);
  };
  const auto swap = [&] {
    other.endpoint->offer(other.id, one.endpoint->outside());
    one.endpoint->offer(one.id, other.endpoint->outside());
  };
  // Both talk. Returns when it happened, or the most, and the longest silence.
  const auto talk = [&](const Milliseconds most, const std::function<bool()>& happened) {
    const auto start = world.now();
    auto longest = net::Clock::duration{};
    one.heardAt = other.heardAt = start;
    while (world.now() < start + most && !happened()) {
      for (auto* const each : {&one, &other}) {
        if (auto* const link = each->endpoint->link(each->id)) {
          constexpr std::size_t kWord = 100;
          link->send(net::Stream::input, net::Bytes(kWord));
        }
        longest = std::max(longest, world.now() - each->heardAt);
      }
      world.run(20ms);
    }
    return std::pair{milliseconds(world.now() - start), milliseconds(longest)};
  };
  const auto never = [] { return false; };

  Values values;
  const auto start = world.now();
  static_cast<void>(one.endpoint->call(world.relayAddress(other.host)));
  world.runUntil([&] { return one.at && other.at; }, 20s);
  values.push_back({"connected after ms", milliseconds(world.now() - start), "less"});
  world.run(300ms);
  swap();
  values.push_back({"direct after ms", talk(20s, isDirect).first, "less"});
  one.moves = 0;
  values.push_back({"longest silence ms", talk(60s, never).second, "less"});
  values.push_back({"changes in a minute", static_cast<double>(one.moves), "less"});
  world.setRouter(1, {.lets = false});
  values.push_back({"silence when it ends ms", talk(15s, never).second, "less"});
  world.setRouter(1, {});
  world.run(300ms);
  swap();
  values.push_back({"direct again after ms", talk(90s, isDirect).first, "less"});
  return values;
}

struct Case {
  std::string name;
  std::function<Values(std::uint64_t)> run;
};

} // namespace

int main(const int count, const char* const* const words) {
  doctest::Context context; // The networks check themselves, also outside of a test.
  context.setAsDefaultForAssertsOutOfTestCases();
  context.setAssertHandler([](const doctest::AssertData& failed) {
    if (failed.m_failed) {
      std::fprintf(stderr, "%s:%d: %s\n", failed.m_file, failed.m_line, failed.m_expr);
      std::exit(1);
    }
  });
  const std::uint64_t first = count > 1 ? std::strtoull(words[1], nullptr, 10) : 0;
  constexpr std::size_t kRuns = 12;
  const NetworkOptions slow{.delay = 15ms, .bytesPerSecond = perSecond(3), .longestQueue = 400ms};
  const NetworkOptions fast{.delay = 5ms, .bytesPerSecond = perSecond(50)};
  const NetworkOptions wifi5{
      .delay = 15ms, .bytesPerSecond = perSecond(5), .longestQueue = 100ms, .likeWifi = true};
  const NetworkOptions wifi20{
      .delay = 15ms, .bytesPerSecond = perSecond(20), .longestQueue = 100ms, .likeWifi = true};
  const NetworkOptions far{
      .delay = 36ms, .bytesPerSecond = perSecond(10), .longestQueue = 1s, .likeFar = true};
  const NetworkOptions relay{
      .delay = 75ms, .jitter = 60ms, .bytesPerSecond = perSecond(10), .longestQueue = 1s};
  const NetworkOptions stops{.delay = 3ms,
                             .jitter = 5ms,
                             .bytesPerSecond = perSecond(18),
                             .longestQueue = 1s,
                             .freezeEvery = 170ms,
                             .freezeFor = 60ms};
  const NetworkOptions loses{
      .delay = 20ms, .jitter = 4ms, .loss = 0.08, .bytesPerSecond = perSecond(10)};
  const NetworkOptions noQueue{
      .delay = 3ms, .jitter = 5ms, .bytesPerSecond = perSecond(20), .longestQueue = 12ms};
  const NetworkOptions home{.delay = 5ms, .bytesPerSecond = perSecond(10), .longestQueue = 100ms};
  const NetworkOptions longQueue{
      .delay = 5ms, .bytesPerSecond = perSecond(10), .longestQueue = 600ms};
  const auto with = [](const auto& what, const auto&... given) {
    return [=](const std::uint64_t seed) { return what(given..., seed); };
  };
  const std::vector<Case> cases{
      {"3 Mbit/s", with(steady, slow)},
      {"50 Mbit/s", with(steady, fast)},
      {"Wi-Fi 5", with(steady, wifi5)},
      {"Wi-Fi 20", with(steady, wifi20)},
      {"far Wi-Fi", with(steady, far)},
      {"relay", with(steady, relay)},
      {"Wi-Fi that stops", with(steady, stops)},
      {"8% lost", with(steady, loses)},
      {"no queue", with(steady, noQueue)},
      {"bad moment, Wi-Fi 5", with(badMoment, wifi5)},
      {"bad moment, Wi-Fi 20", with(badMoment, wifi20)},
      {"bad moment, far", with(badMoment, far)},
      {"bad moment, relay", with(badMoment, relay)},
      {"next to a file", with(shared, home, perSecond(500))},
      {"next to a file, long queue", with(shared, longQueue, perSecond(500))},
      {"small, next to a file", with(shared, longQueue, perSecond(3))},
      {"ways", with(ways, NetworkOptions{.delay = 10ms, .jitter = 5ms})},
      {"ways, 5% lost", with(ways, NetworkOptions{.delay = 30ms, .jitter = 40ms, .loss = 0.05})},
      {"ways, Wi-Fi that stops", with(ways, NetworkOptions{.delay = 10ms,
                                                           .jitter = 20ms,
                                                           .loss = 0.01,
                                                           .freezeEvery = 3s,
                                                           .freezeFor = 350ms})},
  };
  for (const auto& each : cases) {
    std::vector<Values> all(kRuns);
    std::vector<std::thread> threads;
    for (std::size_t run = 0; run < kRuns; ++run) {
      threads.emplace_back([&, run] { all[run] = each.run(first + run + 1); });
    }
    std::ranges::for_each(threads, &std::thread::join);
    for (std::size_t index = 0; index < all.front().size(); ++index) {
      const double sum = std::accumulate(all.begin(), all.end(), 0.0, [&](double now, auto& run) {
        return now + run[index].value;
      });
      std::printf("%s\t%s\t%.3f\t%s\n", each.name.c_str(), all.front()[index].what.c_str(),
                  sum / kRuns, all.front()[index].better);
    }
    std::fflush(stdout);
  }
}
