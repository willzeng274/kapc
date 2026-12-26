#pragma once

#include <video/codec.hpp>

#include <functional>
#include <memory>
#include <optional>

namespace video {

// Decodes frames on its own thread, in the order they are given.
class Receiver {
public:
  // Called on another thread for every frame. There is no picture if it could not
  // be decoded. Then all others are skipped too, until a whole one comes, and
  // wantsWhole says when to ask for it.
  using OnFrame = std::function<void(std::optional<Picture> picture, bool wantsWhole)>;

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
