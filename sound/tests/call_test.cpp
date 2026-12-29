#include <sound/call.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <random>
#include <thread>

using sound::Call;
using sound::kSamplesInPacket;
using sound::Packet;

namespace {

using namespace std::chrono_literals;

// The devices of one person, who hears and says what the test wants, as fast as it wants.
struct Person {
  sound::Fill speaker;
  sound::OnSamples microphone;
  bool isMicrophoneOpen{};
  std::vector<float> hears;
  double tone{}; // In Hz, that this person sings.
  bool talks{};  // Noise in syllables, which is more like a voice.
  std::mt19937 random{1};
  float noise{};
  std::size_t time{};
  float echo{};                                      // Of the speaker in the microphone.
  std::vector<float> air = std::vector<float>(4800); // 50 ms on its way there.

  Call call{[] {},
            {.speaker =
                 [this](sound::Fill fill) {
                   speaker = std::move(fill);
                   return sound::Device{this, [this](void*) { speaker = nullptr; }};
                 },
             .microphone =
                 [this](sound::OnSamples use) {
                   microphone = std::move(use);
                   isMicrophoneOpen = true;
                   return sound::Device{this, [this](void*) {
                                          microphone = nullptr;
                                          isMicrophoneOpen = false;
                                        }};
                 }}};

  void live() {
    std::vector<float> played(kSamplesInPacket);
    if (speaker) {
      speaker(played);
    }
    hears.insert(hears.end(), played.begin(), played.end());
    air.insert(air.end(), played.begin(), played.end());
    std::vector<float> said(kSamplesInPacket);
    for (std::size_t at = 0; at < said.size(); at += 2, ++time) {
      if (talks) {
        constexpr std::size_t kSyllable = sound::kRate / 5;
        const float next = std::normal_distribution<float>{0, 1}(random);
        noise = 0.9F * noise + (time % (2 * kSyllable) < kSyllable ? 0.05F * next : 0);
      }
      const double voice = tone == 0 ? 0
                                     : 0.3 * std::sin(2 * std::numbers::pi * tone *
                                                      static_cast<double>(time) / sound::kRate);
      said[at] = said[at + 1] = static_cast<float>(voice) + noise + echo * air[at];
    }
    air.erase(air.begin(), air.begin() + kSamplesInPacket);
    if (microphone) {
      microphone(said);
    }
  }
  // How much of a tone was heard in the last half second.
  [[nodiscard]] double hearsTone(const double frequency) const {
    constexpr std::size_t kLast = sound::kRate; // Both channels.
    double sine = 0;
    double cosine = 0;
    for (std::size_t at = hears.size() - kLast; at < hears.size(); at += 2) {
      const double angle = std::numbers::pi * frequency * static_cast<double>(at) / sound::kRate;
      sine += hears[at] * std::sin(angle);
      cosine += hears[at] * std::cos(angle);
    }
    return 4 * std::hypot(sine, cosine) / kLast;
  }
};

double loudness(const std::vector<float>& samples, const std::size_t last) {
  double sum = 0;
  for (auto at = samples.size() - last; at < samples.size(); ++at) {
    sum += static_cast<double>(samples[at]) * samples[at];
  }
  return std::sqrt(sum / static_cast<double>(last));
}

// One in the middle, and others around.
struct Room {
  Person middle;
  Person left;
  Person right;

  Room() {
    middle.call.add(1);
    middle.call.add(2);
    left.call.add(0);
    right.call.add(0);
    for (auto* const each : {&middle, &left, &right}) {
      each->call.listen(true);
    }
  }
  void live(const int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      for (auto* const each : {&middle, &left, &right}) {
        each->live();
      }
      for (const auto& [to, packet] : middle.call.take()) {
        (to == 1 ? left : right).call.give(0, packet);
      }
      for (const auto& [to, packet] : left.call.take()) {
        middle.call.give(1, packet);
      }
      for (const auto& [to, packet] : right.call.take()) {
        middle.call.give(2, packet);
      }
    }
  }
};

constexpr double kLow = 300;
constexpr double kMiddle = 500;
constexpr double kHigh = 800;
constexpr double kHeard = 0.05;
constexpr double kNotHeard = 0.01;

} // namespace

TEST_CASE("nobody is heard before the microphone is open") {
  Room room;
  room.left.tone = kLow;
  room.live(100);
  CHECK(!room.left.isMicrophoneOpen);
  CHECK(loudness(room.middle.hears, 48'000) == 0);
  CHECK(!room.left.call.isSpeaking());
}

TEST_CASE("everyone hears everyone else, and not themselves") {
  Room room;
  room.left.tone = kLow;
  room.middle.tone = kMiddle;
  room.right.tone = kHigh;
  for (auto* const each : {&room.left, &room.middle, &room.right}) {
    each->call.setMuted(false);
  }
  room.live(100);
  CHECK(room.left.call.isSpeaking());
  CHECK(room.middle.hearsTone(kLow) > kHeard);
  CHECK(room.middle.hearsTone(kHigh) > kHeard);
  CHECK(room.middle.hearsTone(kMiddle) < kNotHeard);
  CHECK(room.left.hearsTone(kMiddle) > kHeard);
  CHECK(room.left.hearsTone(kHigh) > kHeard);
  CHECK(room.left.hearsTone(kLow) < kNotHeard);

  room.left.call.setMuted(true);
  CHECK(!room.left.isMicrophoneOpen);
  room.live(150);
  CHECK(!room.left.call.isSpeaking());
  CHECK(room.middle.hearsTone(kLow) < kNotHeard);
  CHECK(room.right.hearsTone(kMiddle) > kHeard);
}

TEST_CASE("the others still hear each other after the one in the middle left") {
  Room room;
  room.left.tone = kLow;
  room.middle.tone = kMiddle;
  room.left.call.setMuted(false);
  room.middle.call.setMuted(false);
  room.live(50);
  room.middle.call.listen(false);
  CHECK(!room.middle.isMicrophoneOpen);
  CHECK(room.middle.speaker == nullptr);
  // From now on there is only the clock.
  for (int frame = 0; frame < 150; ++frame) {
    room.live(1);
    std::this_thread::sleep_for(10ms);
  }
  CHECK(room.right.hearsTone(kLow) > kHeard);
  CHECK(room.right.hearsTone(kMiddle) < kNotHeard);
}

TEST_CASE("nobody hears their own echo from the speakers of someone else") {
  Room room;
  room.left.echo = 0.5F;
  room.left.call.setMuted(false);
  room.middle.call.setMuted(false);
  room.middle.talks = true;
  room.live(500);
  CHECK(loudness(room.left.hears, 48'000) > kHeard);
  CHECK(loudness(room.middle.hears, 48'000) < kNotHeard);
}

TEST_CASE("a ring can be heard, and has pauses") {
  sound::Fill fill;
  const auto ring = sound::ring([&](sound::Fill use) {
    fill = std::move(use);
    return std::make_shared<int>();
  });
  std::vector<float> samples(std::size_t{sound::kRate} * 2 * 2); // Two seconds.
  fill(samples);
  CHECK(std::ranges::max(samples) > 0.05F);
  CHECK(std::ranges::max(samples) < 0.3F);
  CHECK(loudness(samples, 48'000) < kNotHeard);
}
