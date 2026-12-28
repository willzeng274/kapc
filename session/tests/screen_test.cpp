#include "connected.hpp"

#include <session/screen_host.hpp>
#include <session/screen_viewer.hpp>

#include <session.hpp>

#include <atomic>
#include <mutex>
#include <thread>

using namespace std::chrono_literals;
using video::Size;

namespace {

constexpr Size kSize{320, 180};

video::Picture plain(const std::uint32_t colour) {
  return video::fromPixels(
      std::vector<std::uint32_t>(static_cast<std::size_t>(kSize.width * kSize.height), colour),
      kSize);
}

// Side a has a screen of one colour, and side b can watch it.
struct Watching {
  Connected both;
  std::mutex mutex;
  std::uint32_t seen{};
  int started{};
  bool works{true};
  std::chrono::milliseconds slow{0};
  std::uint32_t asked{};
  bool pointer{};
  std::weak_ptr<void> taking;
  video::Capture::OnPicture give;

  session::ScreenHost host{[this] { both.a.endpoint.wake(); },
                           [this](const auto& wanted, video::Capture::OnPicture onPicture) {
                             pointer = wanted.withPointer;
                             ++started;
                             asked = wanted.screen;
                             if (works) {
                               onPicture(plain(0xFF2040C0));
                             } else {
                               onPicture(std::nullopt);
                             }
                             give = std::move(onPicture);
                             const auto held = std::make_shared<session::ScreenHost::Pictures>();
                             taking = held;
                             return held;
                           }};
  session::ScreenViewer viewer{[this] { both.b.endpoint.wake(); },
                               [this](const video::Picture& picture) {
                                 std::this_thread::sleep_for(slow);
                                 const std::scoped_lock lock{mutex};
                                 seen = toPixels(picture).front();
                               }};

  Watching() {
    both.a.onMessage = [this](const net::MessageReceived& received) {
      host.on(received.message, both.a.link(), net::Clock::now());
    };
    both.a.update = [this](const net::Time now) { return host.update(both.a.link(), now); };
    both.b.onMessage = [this](const net::MessageReceived& received) {
      viewer.on(received.stream, received.message, net::Clock::now());
    };
    both.b.update = [this](net::Time) {
      viewer.update(both.b.link());
      return net::Time::max();
    };
  }

  // Colours change a little on the way.
  bool sees(const std::uint32_t colour) {
    const std::scoped_lock lock{mutex};
    for (const int shift : {0, 8, 16}) {
      if (std::abs(static_cast<int>(seen >> shift & 0xFF) -
                   static_cast<int>(colour >> shift & 0xFF)) > 10) {
        return false;
      }
    }
    return seen != 0;
  }
};

} // namespace

TEST_CASE("the viewer learns which screens there are") {
  Watching test;
  const std::vector<video::Screen> screens{
      {.id = 7, .name = "Büro", .pixels = {3840, 2160}, .place = {1920, 1080}},
      {.id = 9, .name = "", .pixels = {800, 600}, .left = -800, .top = 20, .place = {800, 600}}};
  test.host.tellScreens(screens, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return test.viewer.screens().size() == 2; }));
  const auto& first = test.viewer.screens()[0];
  CHECK(first.id == 7);
  CHECK(first.name == "Büro");
  CHECK(first.pixels == Size{3840, 2160});
  CHECK(first.place == Size{1920, 1080});
  const auto& second = test.viewer.screens()[1];
  CHECK(second.name.empty());
  CHECK(second.left == -800);
  CHECK(second.top == 20);
}

TEST_CASE("the viewer sees the screen it asked for until it stops") {
  Watching test;
  test.viewer.watch({.screen = 7}, test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  CHECK(test.asked == 7);
  test.give(plain(0xFF30A050));
  CHECK(test.both.runUntil([&] { return test.sees(0xFF30A050); }));
  CHECK(test.pointer);
  test.host.showPointer(false);
  CHECK(test.both.runUntil([&] { return !test.pointer; }));
  test.viewer.stop(test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.taking.expired(); }));
}

TEST_CASE("the viewer hears when it saw all that came of its input") {
  Watching test;
  test.viewer.watch({.screen = 7}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  const auto ask = [&](const auto calm, const auto most) {
    return test.viewer.askSettled(calm, most, test.both.b.link());
  };
  SUBCASE("at once if nothing happens") {
    const auto number = ask(50ms, 5s);
    CHECK(!test.viewer.settled(number));
    CHECK(test.both.runUntil([&] { return test.viewer.settled(number).has_value(); }));
    CHECK(test.viewer.settled(number) == true);
  }
  SUBCASE("only after the last picture was shown, however slow that is") {
    test.slow = 200ms;
    test.give(plain(0xFF30A050));
    const auto number = ask(20ms, 5s);
    CHECK(test.both.runUntil([&] { return test.viewer.settled(number).has_value(); }));
    CHECK(test.sees(0xFF30A050));
  }
  SUBCASE("not before the changes end, but at some time") {
    const auto start = net::Clock::now();
    const auto number = ask(100ms, 400ms);
    std::uint32_t colour = 0xFF102030;
    CHECK(test.both.runUntil([&] {
      test.give(plain(colour += 0x010101));
      return test.viewer.settled(number).has_value();
    }));
    CHECK(net::Clock::now() - start >= 400ms);
    CHECK(test.viewer.settled(number) == false);
  }
}

TEST_CASE("a screen that cannot be captured is tried again") {
  Watching test;
  test.works = false;
  test.viewer.watch({.screen = 7}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.started == 1; }));
  test.works = true;
  CHECK(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  CHECK(test.started == 2);
}

TEST_CASE("the viewer is told that there is no picture, until there is one") {
  Watching test;
  test.works = false;
  test.viewer.watch({.screen = 7}, test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.viewer.dark() != session::Dark::no; }));
  test.works = true;
  CHECK(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  CHECK(test.viewer.dark() == session::Dark::no);
}

TEST_CASE("the picture comes back after a frame that cannot be decoded") {
  Watching test;
  test.viewer.watch({.screen = 7}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  net::Bytes damaged;
  const net::Bytes nonsense(100, std::byte{1});
  REQUIRE(kapb::encode(
      session::Video{
          .watch = 1, .codec = session::Codec::h264, .whole = true, .delay = 0, .data = nonsense},
      damaged));
  test.viewer.on(net::Stream::video, damaged, net::Clock::now());
  // Only a whole frame can be shown now.
  test.give(plain(0xFF30A050));
  CHECK(test.both.runUntil([&] { return test.sees(0xFF30A050); }));
}

TEST_CASE("a viewer that is slow gets fewer pictures instead of old ones") {
  // If all of them were sent, the last would come eight seconds late.
  constexpr std::chrono::seconds kSoon{1};
  Watching test;
  test.slow = std::chrono::milliseconds{50};
  test.viewer.watch({.screen = 7}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  const auto start = net::Clock::now();
  auto next = start;
  std::uint32_t shade = 0;
  // Much faster than it can show them.
  test.both.runUntil([&] {
    const auto now = net::Clock::now();
    if (now >= next) {
      next += std::chrono::milliseconds{10};
      test.give(plain(0xFF000000 | (shade += 0x030201)));
    }
    return now - start > std::chrono::seconds{2};
  });
  test.give(plain(0xFF30A050));
  const auto last = net::Clock::now();
  CHECK(test.both.runUntil([&] { return test.sees(0xFF30A050); }));
  CHECK(net::Clock::now() - last < kSoon);
  const auto statistics = test.viewer.statistics(net::Clock::now());
  CHECK(statistics.delay > test.slow);
  CHECK(statistics.delay < kSoon);
  CHECK(statistics.size == kSize);
  // Each takes 50 ms.
  CHECK(statistics.pictures > 5);
  CHECK(statistics.pictures < 25);
  CHECK(statistics.bytes > 0);
  CHECK(test.viewer.statistics(net::Clock::now() + std::chrono::seconds{2}).pictures == 0);
}

TEST_CASE("video goes on while the answers of the viewer are late") {
  Watching test;
  test.viewer.watch({.screen = 7, .quality = {.perSecond = 60}}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.sees(0xFF2040C0); }));
  // As over a network that pauses. What the viewer says does not get out.
  test.both.b.update = [](net::Time) { return net::Time::max(); };
  std::size_t before = 0;
  int arrived = 0;
  test.both.b.onMessage = [&](const net::MessageReceived& received) {
    arrived += received.stream == net::Stream::video ? 1 : 0;
    test.viewer.on(received.stream, received.message, net::Clock::now());
  };
  for (; before < 15; ++before) {
    test.give(plain(before % 2 == 0 ? 0xFFC04020 : 0xFF2040C0));
    test.both.runFor(std::chrono::milliseconds{16});
  }
  CHECK(arrived > 10);
}

TEST_CASE("video stays below the rate that the viewer asked for") {
  Watching test;
  constexpr std::uint32_t kMost = 100'000;
  test.viewer.watch({.screen = 7, .mostBytes = kMost}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.give != nullptr; }));
  std::size_t bytes = 0;
  test.both.b.onMessage = [&](const net::MessageReceived& received) {
    bytes += received.message.size();
    test.viewer.on(received.stream, received.message, net::Clock::now());
  };
  // Blocks that change all the time.
  std::uint32_t shade = 1;
  const auto start = net::Clock::now();
  constexpr std::chrono::seconds kTime{3};
  test.both.runUntil([&] {
    std::vector<std::uint32_t> pixels;
    for (int y = 0; y < kSize.height; ++y) {
      for (int x = 0; x < kSize.width; ++x) {
        pixels.push_back(0xFF000000 |
                         (shade * static_cast<std::uint32_t>(x / 8 * 7919 + y / 8 * 104'729)));
      }
    }
    shade += 2;
    test.give(video::fromPixels(pixels, kSize));
    return net::Clock::now() - start > kTime;
  });
  // The first second may be used at once.
  CHECK(static_cast<double>(bytes) <
        static_cast<double>(kMost) * (static_cast<double>(kTime.count()) + 1.5));
  CHECK(bytes > 0);
}
