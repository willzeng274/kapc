#pragma once

#include <functional>
#include <memory>
#include <span>

namespace sound {

// Samples as in stream.hpp, any number of them, on another thread.
using OnSamples = std::function<void(std::span<const float>)>;
using Fill = std::function<void(std::span<float>)>;

// These need SDL, started with SDL_INIT_AUDIO and SDL_HINT_AUDIO_INCLUDE_MONITORS.

// What this computer plays, without what this program plays itself on macOS.
class SystemSound {
public:
  explicit SystemSound(OnSamples onSamples);
  // Waits for onSamples, which is not called afterwards.
  ~SystemSound();

private:
  struct State;
  std::shared_ptr<State> state_;
};

class Microphone {
public:
  explicit Microphone(OnSamples onSamples);
  ~Microphone();
  // False if there is none, or this program may not use it.
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

class Speaker {
public:
  explicit Speaker(Fill fill);
  ~Speaker();
  [[nodiscard]] bool works() const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace sound
