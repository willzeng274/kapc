#include "drawing.hpp"

#include <video/receiver.hpp>
#include <video/sender.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include <utility>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using video::Size;

namespace {

constexpr Size kSize{640, 360};
constexpr double kFast = 50e6 / 8;

// A sender and a receiver, with a network that has room at once.
struct Pair {
  std::mutex mutex;
  std::optional<video::Picture> seen;
  std::atomic<int> pictures{};
  std::atomic<int> lost{};
  int frames{};
  double bytesPerSecond{kFast};
  bool loseNext{};

  video::Sender sender;
  video::Receiver receiver{[this](video::Receiver::Decoded decoded) {
    lost += decoded.wantsWhole ? 1 : 0;
    if (decoded.picture) {
      const std::scoped_lock lock{mutex};
      seen = std::move(decoded.picture);
      ++pictures;
    }
  }};

  explicit Pair(const video::Quality& quality = {}) : sender{quality, [] {}} {}

  void run(const Clock::duration time) {
    for (const auto end = Clock::now() + time; Clock::now() < end;) {
      if (auto made = sender.take()) {
        ++frames;
        if (!std::exchange(loseNext, false)) {
          receiver.give(std::move(made->frame));
        }
      }
      sender.setRoom(bytesPerSecond, 0);
      std::this_thread::sleep_for(1ms);
    }
  }
  bool runUntil(const std::function<bool()>& happened) {
    for (const auto end = Clock::now() + 10s; Clock::now() < end && !happened();) {
      run(1ms);
    }
    return happened();
  }
  bool shows(const std::vector<std::uint32_t>& expected) {
    const std::scoped_lock lock{mutex};
    return seen && looksLike(*seen, expected);
  }
  // In decibels. Text looks clean from about 35.
  double sharpness(const std::vector<std::uint32_t>& expected) {
    const std::scoped_lock lock{mutex};
    const auto actual = seen ? toPixels(*seen) : std::vector<std::uint32_t>{};
    if (actual.size() != expected.size()) {
      return 0;
    }
    double sum = 0;
    for (std::size_t at = 0; at < actual.size(); ++at) {
      const double off = static_cast<double>(actual[at] >> 8 & 0xFF) - (expected[at] >> 8 & 0xFF);
      sum += off * off;
    }
    return 10 * std::log10(255 * 255 / (sum / static_cast<double>(actual.size()) + 0.1));
  }
  Size size() {
    const std::scoped_lock lock{mutex};
    return seen ? seen->size() : Size{};
  }
};

} // namespace

TEST_CASE("the other side sees what is shown, and nothing is sent while it stays the same") {
  Pair pair;
  for (int step = 0; step < 20; ++step) {
    pair.sender.show(fromPixels(pixels(kSize, step), kSize));
    pair.run(17ms);
  }
  pair.run(2s);
  CHECK(pair.runUntil([&] { return pair.shows(pixels(kSize, 19)); }));
  CHECK(pair.pictures > 5);
  const int before = pair.frames;
  pair.run(500ms);
  CHECK(pair.frames == before);
}

TEST_CASE("a small change on a fast network takes one frame") {
  Pair pair;
  pair.sender.show(fromPixels(pixels(kSize, 0), kSize));
  pair.run(2s);
  const int before = pair.frames;
  pair.sender.show(fromPixels(pixels(kSize, 1), kSize));
  CHECK(pair.runUntil([&] { return pair.shows(pixels(kSize, 1)); }));
  pair.run(500ms);
  CHECK(pair.frames == before + 1);
}

TEST_CASE("only the newest picture is sent when there was no room") {
  Pair pair;
  pair.sender.show(fromPixels(pixels(kSize, 0), kSize));
  std::this_thread::sleep_for(100ms);
  CHECK(!pair.sender.take());
  for (int step = 1; step < 10; ++step) {
    pair.sender.show(fromPixels(pixels(kSize, step), kSize));
  }
  while (pair.pictures == 0) {
    pair.run(1ms);
  }
  CHECK(pair.shows(pixels(kSize, 9)));
}

TEST_CASE("pictures are smaller while the network is slow") {
  const Size large{1920, 1080};
  Pair pair;
  pair.bytesPerSecond = 1e6 / 8;
  pair.sender.show(fromPixels(pixels(large, 0), large));
  CHECK(pair.runUntil([&] { return pair.pictures > 0; }));
  CHECK(pair.size().width < large.width);
  pair.bytesPerSecond = kFast;
  // Also when nothing on the screen changes.
  CHECK(pair.runUntil([&] { return pair.size() == large; }));
}

TEST_CASE("one smaller size on a slow network does not lead to the next") {
  // A page that scrolls by whole pixels, which takes little after the first picture.
  const Size large{1280, 720};
  constexpr int kLine = 24;
  constexpr int kStep = 4;
  std::minstd_rand random{1};
  std::vector<std::uint32_t> page(static_cast<std::size_t>(large.width) * 3000, 0xFFFFFFFF);
  for (std::size_t at = 0; at < page.size(); ++at) {
    const auto row = static_cast<int>(at) / large.width % kLine;
    page[at] = row < 14 && random() % 3 == 0 ? 0xFF202428 : page[at];
  }
  constexpr double kSlow = 1.5e6 / 8;
  constexpr double kGuess = 20e6 / 8; // What a connection begins with.
  std::atomic<int> width{};
  std::atomic<int> changes{};
  video::Receiver receiver{[&](const video::Receiver::Decoded& decoded) {
    if (decoded.picture) {
      const int now = decoded.picture->size().width;
      changes += width.exchange(now) != now ? 1 : 0;
    }
  }};
  video::Sender sender{{.perSecond = 30}, [] {}};
  sender.hurry(true);
  double unsent = 0;
  const auto start = Clock::now();
  auto before = start;
  auto next = start;
  for (int number = 0; before < start + 6s;) {
    std::this_thread::sleep_for(1ms);
    const auto now = Clock::now();
    unsent = std::max(unsent - kSlow * std::chrono::duration<double>{now - before}.count(), 0.0);
    before = now;
    if (now >= next) {
      next += 33ms;
      const auto from = page.begin() + std::ptrdiff_t{large.width} * (number++ * kStep);
      sender.show(fromPixels({from, from + std::ptrdiff_t{large.width} * large.height}, large));
    }
    if (auto made = sender.take()) {
      unsent += static_cast<double>(made->frame.bytes.size());
      receiver.give(std::move(made->frame));
    }
    sender.setRoom(now < start + 500ms ? kGuess : kSlow, static_cast<std::size_t>(unsent));
  }
  CHECK(width > large.width / 2);
  CHECK(changes <= 3);
}

TEST_CASE("what does not move is shown as large as it is, however slow the network") {
  const Size large{1920, 1080};
  Pair pair;
  pair.bytesPerSecond = 1e6 / 8;
  pair.sender.show(fromPixels(pixels(large, 0), large));
  CHECK(pair.runUntil([&] { return pair.size() == large; }));
  // And stays so while only little changes, as when someone types.
  bool gotSmaller = false;
  for (int step = 1; step < 20; ++step) {
    pair.sender.show(fromPixels(pixels(large, step), large));
    pair.run(100ms);
    gotSmaller |= pair.size() != large;
  }
  CHECK(!gotSmaller);
}

TEST_CASE("text stays sharp while someone types on a slow network") {
  const Size large{1280, 720};
  std::minstd_rand random{1};
  std::vector<std::uint32_t> page(static_cast<std::size_t>(large.width) * large.height);
  std::ranges::generate(page, [&] { return random() % 4 == 0 ? 0xFF202428 : 0xFFFFFFFF; });
  Pair pair;
  pair.bytesPerSecond = 0.7e6 / 8;
  pair.sender.hurry(true);
  for (int letter = 0; letter < 40; ++letter) {
    std::fill_n(page.begin() + std::ptrdiff_t{letter} * 9, 6, 0xFF0040C0);
    pair.sender.show(fromPixels(page, large));
    pair.run(150ms);
  }
  CHECK(pair.size() == large);
  // Some systems give the same picture again and again.
  for (int same = 0; same < 200; ++same) {
    pair.sender.show(fromPixels(page, large));
    pair.run(33ms);
  }
  CHECK(pair.runUntil([&] { return pair.size() == large && pair.sharpness(page) > 30; }));
}

TEST_CASE("a lost frame is noticed, and a whole one makes up for it") {
  Pair pair;
  pair.loseNext = true; // The first, which all others need.
  pair.sender.show(fromPixels(pixels(kSize, 0), kSize));
  CHECK(pair.runUntil([&] { return pair.lost == 1; }));
  CHECK(pair.pictures == 0);
  pair.sender.sendWhole();
  CHECK(pair.runUntil([&] { return pair.shows(pixels(kSize, 0)); }));
  CHECK(pair.lost == 1);
}

TEST_CASE("a picture is never larger than asked for") {
  Pair pair{{.largest = {1280, 720}}};
  const Size large{1920, 1200};
  pair.sender.show(fromPixels(pixels(large, 0), large));
  CHECK(pair.runUntil([&] { return pair.pictures > 0; }));
  CHECK(pair.size() == Size{1152, 720});
}

TEST_CASE("video leaves room for the mouse, however fast the network is") {
  const auto bytesIn = [](const bool inHurry) {
    std::minstd_rand random{1};
    video::Sender sender{{}, [] {}};
    sender.hurry(inHurry);
    std::size_t bytes = 0;
    for (const auto end = Clock::now() + 2s; Clock::now() < end;) {
      std::vector<std::uint32_t> pixels(static_cast<std::size_t>(kSize.width * kSize.height));
      std::ranges::generate(pixels,
                            [&] { return 0xFF000000 | static_cast<std::uint32_t>(random()); });
      sender.show(video::fromPixels(pixels, kSize));
      sender.setRoom(kFast, 0);
      std::this_thread::sleep_for(10ms);
      const auto made = sender.take();
      bytes += made ? made->frame.bytes.size() : 0;
    }
    return bytes;
  };
  CHECK(bytesIn(true) * 4 < bytesIn(false));
}

TEST_CASE("pictures get smaller before there are too few") {
  const Size size{1280, 720};
  // Noise needs far more than this for sharp pictures.
  constexpr double kSlow = 2e6 / 8;
  std::vector<video::Picture> noise;
  std::minstd_rand random{1};
  for (int number = 0; number < 8; ++number) {
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(size.width * size.height));
    std::ranges::generate(pixels,
                          [&] { return 0xFF000000 | static_cast<std::uint32_t>(random()); });
    noise.push_back(video::fromPixels(pixels, size));
  }
  const auto sizeWith = [&](const int least) {
    std::atomic<int> width{};
    video::Receiver receiver{[&](const video::Receiver::Decoded& decoded) {
      width = decoded.picture ? decoded.picture->size().width : width.load();
    }};
    video::Sender sender{{.perSecond = 60, .leastPerSecond = least}, [] {}};
    double unsent = 0;
    const auto start = Clock::now();
    auto before = start;
    auto next = start;
    std::size_t number = 0;
    while (before < start + 4s) {
      std::this_thread::sleep_for(1ms);
      const auto now = Clock::now();
      unsent = std::max(0.0, unsent - kSlow * std::chrono::duration<double>{now - before}.count());
      before = now;
      if (now >= next) {
        next += 16'667us;
        sender.show(noise[number++ % noise.size()]);
      }
      if (auto made = sender.take()) {
        unsent += static_cast<double>(made->frame.bytes.size());
        receiver.give(std::move(made->frame));
      }
      sender.setRoom(kSlow, static_cast<std::size_t>(unsent));
    }
    return width.load();
  };
  const auto withMany = sizeWith(55);
  CHECK(withMany < size.width);
  CHECK(withMany <= sizeWith(5));
}
