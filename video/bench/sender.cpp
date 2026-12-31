// How good video is on slow networks, for tools/constants.py. It uses the real encoder, so it takes
// as long as what it shows. Each line has a case, what was measured, the value, and whether less
// or more of it is better.

#include <video/receiver.hpp>
#include <video/sender.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Seconds = std::chrono::duration<double>;
using video::Picture;
using video::Size;
using Pixels = std::vector<std::uint32_t>;

constexpr Size kScreen{1280, 800};
constexpr std::size_t kWidth = kScreen.width;
constexpr int kPerSecond = 30;
constexpr auto kMoves = 7s;
constexpr auto kRests = 4s;
constexpr auto kDelay = 30ms;
constexpr double kBegins = 5e6 / 8; // What a connection sends before it knows better.
constexpr auto kUnknown = 500ms;
constexpr double kShare = 0.9; // Of the network, as in session/screen_host.cpp.

// Lines of something like letters, far more than fit on the screen.
Pixels makePage(const int height) {
  constexpr int kLine = 22;
  constexpr int kLetter = 9;
  std::minstd_rand random{1};
  Pixels page(kWidth * static_cast<std::size_t>(height), 0xFFFFFFFF);
  for (int top = 4; top + kLine < height; top += kLine) {
    for (int left = 12; left + kLetter < kScreen.width - 200; left += kLetter) {
      const auto shape = random();
      if (shape % 6 == 0) {
        continue; // Between two words.
      }
      for (int y = 0; y < 13; ++y) {
        for (int x = 0; x < kLetter - 2; ++x) {
          if ((shape >> (y / 3 * 4 + x / 2) & 1) != 0) {
            page[static_cast<std::size_t>(top + y) * kWidth + static_cast<std::size_t>(left + x)] =
                0xFF202428;
          }
        }
      }
    }
  }
  return page;
}

struct Case {
  std::string name;
  std::function<Pixels(int)> draw;                 // The picture with this number.
  std::function<double(Clock::duration)> megabits; // Of the network at this time.
  bool inHurry{true};
  int changesEvery{1}; // Only pictures with something new are captured.
};

double decibels(const Pixels& one, const Picture& shown) {
  const auto other = video::toPixels(shown);
  const auto size = shown.size();
  double sum = 0;
  for (int y = 0; y < kScreen.height; ++y) {
    const auto row = static_cast<std::size_t>(y * size.height / kScreen.height * size.width);
    for (int x = 0; x < kScreen.width; ++x) {
      const auto at = static_cast<std::size_t>(y * kScreen.width + x);
      const auto from = row + static_cast<std::size_t>(x * size.width / kScreen.width);
      const double green = static_cast<double>(one[at] >> 8 & 0xFF) - (other[from] >> 8 & 0xFF);
      sum += green * green;
    }
  }
  return 10 * std::log10(255 * 255 / std::max(sum / static_cast<double>(one.size()), 0.1));
}

double at(std::vector<double> values, const double part) {
  if (values.empty()) {
    return 0;
  }
  std::ranges::sort(values);
  return values[static_cast<std::size_t>(part * static_cast<double>(values.size() - 1))];
}

void run(const Case& what) {
  struct Frame {
    int number{};
    Clock::time_point arrives;
    std::size_t bytes{};
    bool isNew{};
    std::optional<Picture> picture{};
  };
  std::mutex mutex;
  std::vector<Frame> frames;
  std::size_t decoded = 0;
  video::Receiver receiver{[&](video::Receiver::Decoded next) {
    const std::scoped_lock lock{mutex};
    frames[decoded++].picture = std::move(next.picture);
  }};

  const auto last = static_cast<int>(kMoves / 1s) * kPerSecond;
  std::vector<Pixels> drawn;
  std::vector<Picture> pictures;
  for (int number = 0; number < last; ++number) {
    drawn.push_back(what.draw(number));
    pictures.push_back(video::fromPixels(drawn.back(), kScreen));
  }

  video::Sender sender{{.perSecond = kPerSecond}, [] {}};
  sender.hurry(what.inHurry);
  std::vector<std::pair<Clock::time_point, int>> shown;
  const auto start = Clock::now();
  auto before = start;
  double unsent = 0;
  for (int number = 0; before < start + kMoves + kRests;) {
    std::this_thread::sleep_for(1ms);
    const auto now = Clock::now();
    const double room = what.megabits(now - start) * 1e6 / 8;
    unsent = std::max(unsent - room * Seconds{now - before}.count(), 0.0);
    before = now;
    if (number < last && now >= start + number * Clock::duration{1s} / kPerSecond) {
      if (number % what.changesEvery == 0) {
        shown.emplace_back(now, number);
        sender.show(pictures[static_cast<std::size_t>(number)]);
      }
      ++number;
    }
    if (auto made = sender.take()) {
      const auto bytes = made->frame.bytes.size();
      unsent += static_cast<double>(bytes);
      const auto takes = std::chrono::duration_cast<Clock::duration>(Seconds{unsent / room});
      const bool isNew = made->shown.has_value();
      int which = frames.empty() ? 0 : frames.back().number;
      for (const auto& [time, each] : shown) {
        which = isNew && time <= *made->shown ? each : which;
      }
      {
        const std::scoped_lock lock{mutex};
        frames.push_back({which, now + takes + kDelay, bytes, isNew});
      }
      receiver.give(std::move(made->frame));
    }
    const double told = now - start < kUnknown ? kBegins : room * kShare;
    sender.setRoom(told, static_cast<std::size_t>(unsent));
  }
  std::this_thread::sleep_for(500ms); // The last ones are still being decoded.

  std::vector<double> ages;
  std::vector<double> quality;
  std::size_t bytesAfter = 0;
  int changes = 0;
  Size size{};
  const auto stops = start + kMoves;
  // When, and how sharp. The last one before it stood still counts from then on.
  std::vector<std::pair<double, double>> sharper{{0, 0}};
  const std::scoped_lock lock{mutex};
  for (std::size_t index = 0; index < frames.size(); ++index) {
    const auto& frame = frames[index];
    if (!frame.picture) {
      continue;
    }
    changes += size != Size{} && size != frame.picture->size() ? 1 : 0;
    size = frame.picture->size();
    if (frame.isNew) {
      const auto from =
          std::ranges::find(shown, frame.number, [](const auto& each) { return each.second; });
      ages.push_back(Seconds{frame.arrives - from->first}.count() * 1000);
    }
    const auto& real = drawn[static_cast<std::size_t>(frame.number)];
    if (frame.arrives < stops) {
      if (index + 1 == frames.size() || frames[index + 1].arrives >= stops) {
        sharper.front().second = decibels(real, *frame.picture);
      }
      constexpr std::size_t kEvery = 7; // Enough, and it takes a while.
      if (index % kEvery == 0) {
        quality.push_back(decibels(real, *frame.picture));
      }
    } else {
      bytesAfter += frame.bytes;
      sharper.emplace_back(Seconds{frame.arrives - stops}.count() * 1000,
                           decibels(real, *frame.picture));
    }
  }
  const auto say = [&](const char* const measured, const double value, const char* const better) {
    std::printf("%s\t%s\t%.2f\t%s\n", what.name.c_str(), measured, value, better);
  };
  say("pictures/s", static_cast<double>(ages.size()) / Seconds{kMoves}.count(), "more");
  say("age ms", at(ages, 0.5), "less");
  say("age 90% ms", at(ages, 0.9), "less");
  say("moving dB", at(quality, 0.5), "more");
  say("moving 10% dB", at(quality, 0.1), "more");
  say("size changes", changes, "less");
  const double best =
      std::ranges::max_element(sharper, {}, &std::pair<double, double>::second)->second;
  const auto soon =
      std::ranges::find_if(sharper, [&](const auto& each) { return each.second >= best - 1; });
  say("still dB", best, "more");
  say("sharp after ms", soon->first, "less");
  say("kB while still", static_cast<double>(bytesAfter) / 1000, "less");
  std::fflush(stdout);
}

} // namespace

int main() {
  constexpr int kRoom = 9000; // Rows, enough for the fastest scrolling.
  static const auto page = makePage(kRoom);
  const auto scrolled = [](const int step) {
    return [step](const int number) {
      const auto from = page.begin() + static_cast<std::ptrdiff_t>(number) * step * kScreen.width;
      return Pixels{from, from + static_cast<std::ptrdiff_t>(kScreen.width) * kScreen.height};
    };
  };
  constexpr int kTyped = 4; // A letter about eight times a second.
  const auto typed = [](const int number) {
    Pixels now{page.begin(),
               page.begin() + static_cast<std::ptrdiff_t>(kScreen.width) * kScreen.height};
    for (int letter = 0; letter < number / kTyped; ++letter) {
      for (int y = 400; y < 413; ++y) {
        for (int x = 0; x < 6; ++x) {
          now[static_cast<std::size_t>(y * kScreen.width + 20 + letter * 9 + x)] = 0xFF0040C0;
        }
      }
    }
    return now;
  };
  const auto film = [](const int number) { // Soft shapes that move, with some grain, in a window.
    static std::minstd_rand random{2};
    Pixels now{page.begin(),
               page.begin() + static_cast<std::ptrdiff_t>(kScreen.width) * kScreen.height};
    for (int y = 100; y < 640; ++y) {
      for (int x = 100; x < 1060; ++x) {
        const double wave = std::sin((x + number * 5) * 0.013) + std::cos((y - number * 3) * 0.017);
        const auto grain = static_cast<int>(random() % 13);
        const auto light = static_cast<std::uint32_t>(128 + 50 * wave + grain);
        now[static_cast<std::size_t>(y * kScreen.width + x)] =
            0xFF000000 | light << 16 | light << 8 | (255 - light);
      }
    }
    return now;
  };
  const auto steady = [](const double megabits) {
    return [megabits](Clock::duration) { return megabits; };
  };
  const auto drops = [](const Clock::duration time) {
    return time > 2s && time < 4500ms ? 1.0 : 10.0;
  };
  const auto stops = [](const Clock::duration time) { return time % 1700ms < 250ms ? 0.05 : 6.0; };
  const std::vector<Case> cases{
      {"scroll at 1", scrolled(4), steady(1)},
      {"scroll at 3", scrolled(4), steady(3)},
      {"fast scroll at 3", scrolled(33), steady(3)},
      {"fast scroll at 10", scrolled(33), steady(10)},
      {.name = "typing at 1", .draw = typed, .megabits = steady(1), .changesEvery = kTyped},
      {.name = "other pages at 1",
       .draw = scrolled(27),
       .megabits = steady(1),
       .changesEvery = kPerSecond},
      {.name = "other pages at 5",
       .draw = scrolled(27),
       .megabits = steady(5),
       .changesEvery = kPerSecond},
      {"film at 2", film, steady(2)},
      {"film at 8", film, steady(8)},
      {"scroll, 10 falls to 1", scrolled(12), drops},
      {"scroll at 6 that stops", scrolled(12), stops},
      {"nobody controls, at 3", scrolled(12), steady(3), false},
  };
  std::ranges::for_each(cases, run);
}
