#pragma once

#include <sound/devices.hpp>
#include <sound/stream.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace sound {

// Takes what this computer plays out of what its microphone hears, and other noise too.
class EchoFilter {
public:
  EchoFilter();
  ~EchoFilter();
  // 10 ms each, in this order.
  void played(std::span<const float> samples);
  void clean(std::span<float> samples);

private:
  struct State;
  std::unique_ptr<State> state_;
};

// What this program plays besides a call, so that the microphone does not send it. From any thread.
class AlsoPlayed {
public:
  AlsoPlayed();
  ~AlsoPlayed();
  void give(std::span<const float> samples);
  // Nothing is kept before that.
  void want(bool on);
  void take(std::span<float> samples);

private:
  struct State;
  std::unique_ptr<State> state_;
};

// Calls it every 10 ms, on a thread of its own, until the result is gone.
[[nodiscard]] Device tick(std::function<void()> use);

// People at other computers who hear each other and whoever is here. What one of them says goes to
// all others, so they do not need a connection to each other.
class Call {
public:
  struct Devices {
    std::function<Device(Fill)> speaker = play;
    std::function<Device(OnSamples)> microphone = recordMicrophone;
    std::function<Device(std::function<void()>)> clock = tick;
    std::shared_ptr<AlsoPlayed> alsoPlayed = std::make_shared<AlsoPlayed>();
  };
  // wake is called on another thread when there is something to take.
  Call(std::function<void()> wake, Devices devices);
  ~Call();

  using Id = std::uint32_t;
  void add(Id other);
  void remove(Id other);
  void give(Id from, const Packet& packet);
  [[nodiscard]] std::vector<std::pair<Id, Packet>> take();

  // Whether someone here takes part. If not, as at first, the others still hear each other.
  void listen(bool on);
  // The microphone is closed while it is on, as at first.
  void setMuted(bool on);
  // Whether someone here says something right now.
  [[nodiscard]] bool isSpeaking() const;
  // The loudest that the microphone gave since the last call, from 0 to 1. Exactly 0 is one that is
  // switched off, such as in a laptop that is closed.
  [[nodiscard]] float loudest();

private:
  struct State;
  std::shared_ptr<State> state_;
};

// Two soft notes, again and again, until the result is gone.
[[nodiscard]] Device ring(const std::function<Device(Fill)>& speaker);

} // namespace sound
