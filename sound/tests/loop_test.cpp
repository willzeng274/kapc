#include "driver/loop.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <vector>

using sound::Loop;

namespace {

constexpr std::size_t kFrames = 512;

// Frames that count up from 1.
struct Tape {
  std::unique_ptr<Loop> loop{std::make_unique<Loop>()};
  float next{1};
  std::int64_t time{1'000'000};

  void write(const std::size_t frames = kFrames) {
    std::vector<float> samples;
    for (std::size_t frame = 0; frame < frames; ++frame) {
      samples.insert(samples.end(), Loop::kChannels, next++);
    }
    loop->write(samples);
  }
  std::vector<float> read(const std::size_t frames = kFrames) {
    std::vector<float> samples(frames * Loop::kChannels, -1);
    loop->read(time, samples);
    time += static_cast<std::int64_t>(frames);
    return samples;
  }
};

bool isSilent(const std::vector<float>& samples) {
  return std::ranges::all_of(samples, [](const float sample) { return sample == 0; });
}

} // namespace

TEST_CASE("everything that is played is recorded once and in order") {
  Tape tape;
  std::vector<float> heard;
  for (int round = 0; round < 200; ++round) {
    tape.write();
    // The two do not take equal parts.
    for (const auto part : {std::size_t{100}, kFrames - 100}) {
      const auto samples = tape.read(part);
      if (!isSilent(samples)) {
        heard.insert(heard.end(), samples.begin(), samples.end());
      }
    }
  }
  REQUIRE(heard.size() > 190 * kFrames * Loop::kChannels);
  for (std::size_t at = Loop::kChannels; at < heard.size(); ++at) {
    REQUIRE(heard[at] == heard[at - Loop::kChannels] + 1);
  }
}

TEST_CASE("two programs hear the same") {
  Tape tape;
  tape.write(2000);
  static_cast<void>(tape.read());
  tape.write();
  const auto one = tape.read();
  tape.time -= static_cast<std::int64_t>(kFrames);
  CHECK(tape.read() == one);
  CHECK(!isSilent(one));
}

TEST_CASE("it is silent when nothing is played, and nothing old comes back") {
  Tape tape;
  CHECK(isSilent(tape.read()));
  tape.write(2000);
  while (!isSilent(tape.read())) {
  }
  CHECK(isSilent(tape.read()));
  tape.write(2000);
  const auto again = tape.read();
  CHECK(!isSilent(again));
  CHECK(again.front() > 2000);
}
