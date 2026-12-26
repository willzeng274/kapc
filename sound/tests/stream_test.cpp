#include <sound/stream.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

using sound::Encoder;
using sound::kSamplesInPacket;
using sound::Packet;
using sound::Player;

namespace {

constexpr double kTone = 440; // Hertz

// A tone that goes on where the last call ended.
class Tone {
public:
  std::vector<float> next(const std::size_t samples) {
    std::vector<float> result;
    for (std::size_t at = 0; at < samples / sound::kChannels; ++at) {
      const auto value =
          static_cast<float>(0.5 * std::sin(2 * std::numbers::pi * kTone *
                                            static_cast<double>(time_++) / sound::kRate));
      result.insert(result.end(), sound::kChannels, value);
    }
    return result;
  }

private:
  std::size_t time_{};
};

double loudness(const std::vector<float>& samples) {
  double sum = 0;
  for (const float sample : samples) {
    sum += static_cast<double>(sample) * sample;
  }
  return std::sqrt(sum / static_cast<double>(samples.size()));
}

// How much of it is the tone, from 0 to 1.
double purity(const std::vector<float>& samples) {
  double sine = 0;
  double cosine = 0;
  for (std::size_t at = 0; at < samples.size(); at += sound::kChannels) {
    const double angle =
        2 * std::numbers::pi * kTone * static_cast<double>(at / sound::kChannels) / sound::kRate;
    sine += samples[at] * std::sin(angle);
    cosine += samples[at] * std::cos(angle);
  }
  const double count = static_cast<double>(samples.size()) / sound::kChannels;
  return std::hypot(sine, cosine) / count * std::numbers::sqrt2 / loudness(samples);
}

struct Wire {
  Tone tone;
  Encoder encoder;
  Player player;

  Packet packet() {
    encoder.give(tone.next(kSamplesInPacket));
    auto result = encoder.take();
    REQUIRE(result);
    return *result;
  }
  std::vector<float> play(const std::size_t samples = kSamplesInPacket) {
    std::vector<float> result(samples);
    player.play(result);
    return result;
  }
};

} // namespace

TEST_CASE("a tone sounds the same on the other side") {
  Wire wire;
  std::vector<float> heard;
  for (int packet = 0; packet < 100; ++packet) {
    wire.player.give(wire.packet());
    // Sound cards do not ask for whole packets.
    const auto some = wire.play(300);
    const auto rest = wire.play(kSamplesInPacket - 300);
    if (packet >= 50) {
      heard.insert(heard.end(), some.begin(), some.end());
      heard.insert(heard.end(), rest.begin(), rest.end());
    }
  }
  CHECK(loudness(heard) == doctest::Approx(0.5 / std::numbers::sqrt2).epsilon(0.02));
  CHECK(purity(heard) > 0.99);
}

TEST_CASE("nobody hears that every fourth packet is lost") {
  Wire wire;
  std::vector<float> heard;
  for (int packet = 0; packet < 200; ++packet) {
    const auto next = wire.packet();
    if (packet % 4 != 0) {
      wire.player.give(next);
    }
    const auto played = wire.play();
    if (packet >= 50) {
      heard.insert(heard.end(), played.begin(), played.end());
    }
  }
  CHECK(purity(heard) > 0.99);
}

TEST_CASE("packets that change places are played in order") {
  Wire wire;
  std::vector<float> heard;
  for (int pair = 0; pair < 100; ++pair) {
    const auto first = wire.packet();
    wire.player.give(wire.packet());
    wire.player.give(first);
    const auto played = wire.play(2 * kSamplesInPacket);
    if (pair >= 25) {
      heard.insert(heard.end(), played.begin(), played.end());
    }
  }
  CHECK(purity(heard) > 0.99);
}

TEST_CASE("it waits longer on a network with long delays, and not on a good one") {
  Wire wire;
  std::mt19937 random{1};
  std::vector<std::pair<int, Packet>> onTheWay;
  int badAtTheEnd = 0;
  for (int time = 0; time < 1000; ++time) {
    onTheWay.emplace_back(time + static_cast<int>(random() % 8), wire.packet());
    std::erase_if(onTheWay, [&](const auto& sent) {
      if (sent.first > time) {
        return false;
      }
      wire.player.give(sent.second);
      return true;
    });
    const auto played = wire.play();
    badAtTheEnd += time >= 500 && loudness(played) < 0.3 ? 1 : 0;
  }
  CHECK(badAtTheEnd < 5);
  for (int time = 0; time < 9000; ++time) {
    wire.player.give(wire.packet());
    wire.play();
  }
  CHECK(wire.player.packetsWaiting() <= 3);
}

TEST_CASE("sound does not get later when the other clock is faster, or after a pause") {
  Wire wire;
  for (int time = 0; time < 1000; ++time) {
    wire.player.give(wire.packet());
    if (time % 50 == 0) {
      wire.player.give(wire.packet());
    }
    wire.play();
  }
  CHECK(wire.player.packetsWaiting() < 6);
  for (int packet = 0; packet < 30; ++packet) {
    wire.player.give(wire.packet());
  }
  for (int time = 0; time < 100; ++time) {
    wire.player.give(wire.packet());
    wire.play();
  }
  CHECK(wire.player.packetsWaiting() < 6);
}

TEST_CASE("silence is not sent, and sound starts again after it") {
  Wire wire;
  static_cast<void>(wire.packet());
  const std::vector<float> silence(kSamplesInPacket);
  int sent = 0;
  for (int packet = 0; packet < 100; ++packet) {
    wire.encoder.give(silence);
    sent += wire.encoder.take() ? 1 : 0;
    CHECK(loudness(wire.play()) < 0.01);
  }
  CHECK(sent <= 1);
  std::vector<float> heard;
  for (int packet = 0; packet < 20; ++packet) {
    wire.player.give(wire.packet());
    heard = wire.play();
  }
  CHECK(loudness(heard) > 0.3);
}

TEST_CASE("nonsense from the network does no harm") {
  Player player;
  std::mt19937 random{1};
  std::vector<float> samples(kSamplesInPacket);
  for (int round = 0; round < 2000; ++round) {
    sound::Bytes noise(random() % 100);
    std::ranges::generate(noise, [&] { return static_cast<std::byte>(random()); });
    player.give({.number = static_cast<std::uint32_t>(random()), .sound = noise, .before = noise});
    player.play(samples);
  }
  CHECK(player.packetsWaiting() < 100);
}
