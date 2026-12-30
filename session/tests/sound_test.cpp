#include "connected.hpp"

#include <session/sound_share.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using session::SoundShare;

namespace {

// Devices that only work when a test says so.
struct Fake {
  sound::OnSamples system;
  sound::OnSamples microphone;
  std::vector<sound::Fill> speakers;
  std::weak_ptr<void> recording;

  SoundShare::Devices devices() {
    const auto record = [this](sound::OnSamples& slot) {
      return [this, &slot](sound::OnSamples onSamples) -> std::shared_ptr<void> {
        slot = std::move(onSamples);
        const auto held = std::make_shared<int>();
        recording = held;
        return held;
      };
    };
    const auto play = [this](sound::Fill fill) -> std::shared_ptr<void> {
      speakers.push_back(std::move(fill));
      return std::make_shared<int>();
    };
    return {
        .system = record(system), .microphone = record(microphone), .speaker = play, .voice = play};
  }
};

struct Sounding {
  Connected both;
  Fake hostDevices;
  Fake viewerDevices;
  SoundShare host{[] {}, hostDevices.devices()};
  SoundShare viewer{[] {}, viewerDevices.devices()};

  Sounding() {
    host.allowSystem(true);
    host.allowVoice(true);
    connect(both.a, host);
    connect(both.b, viewer);
  }
  static void connect(Connected::Side& side, SoundShare& share) {
    side.onMessage = [&](const net::MessageReceived& received) { share.on(received.message); };
    side.onDatagram = [&](const net::Bytes& data) { share.onDatagram(data); };
    side.update = [&](net::Time) {
      share.update(side.link());
      return net::Time::max();
    };
  }

  // The loudest sample that comes out while a tone goes in.
  float loudest(const sound::OnSamples& in, const Fake& out) {
    float result = 0;
    int time = 0;
    both.runUntil([&] {
      std::vector<float> samples(sound::kSamplesInPacket);
      std::ranges::generate(samples,
                            [&] { return 0.5F * std::sin(static_cast<float>(time++) / 30); });
      in(samples);
      for (const auto& fill : out.speakers) {
        fill(samples);
        result = std::max(result, *std::ranges::max_element(samples));
      }
      return result > 0.4F;
    });
    return result;
  }
};

} // namespace

TEST_CASE("what one computer plays comes out of the other") {
  Sounding test;
  test.viewer.listen(true, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.hostDevices.system != nullptr; }));
  CHECK(test.loudest(test.hostDevices.system, test.viewerDevices) > 0.4F);
  test.viewer.listen(false, test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.hostDevices.recording.expired(); }));
}

TEST_CASE("the microphone goes the other way") {
  Sounding test;
  test.viewer.speak(true);
  CHECK(test.loudest(test.viewerDevices.microphone, test.hostDevices) > 0.4F);
  test.viewer.speak(false);
  CHECK(test.viewerDevices.recording.expired());
}
