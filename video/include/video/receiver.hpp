#pragma once

#include <video/codec.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

namespace video {

// Decodes frames on its own thread, in the order they are given.
class Receiver {
public:
  struct Decoded {
    // Nothing if it could not be decoded. Then all others are skipped too, until a
    // whole one comes.
    std::optional<Picture> picture{};
    bool wantsWhole{}; // Now is when to ask for one.
    std::chrono::microseconds took{};
    bool inHardware{};
  };
  // Called on another thread for every frame.
  using OnFrame = std::function<void(Decoded decoded)>;

  explicit Receiver(OnFrame onFrame);
  ~Receiver();
  Receiver(Receiver&&) noexcept;
  Receiver& operator=(Receiver&&) noexcept;

  void give(Frame frame);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace video
