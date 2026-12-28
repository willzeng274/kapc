#pragma once

#include <video/codec.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>

namespace video {

struct Quality {
  Size largest{3840, 2160}; // Larger pictures are scaled.
  int perSecond{60};
  // While the network is slow, pictures get smaller before there are fewer.
  int leastPerSecond{15};
  bool operator==(const Quality&) const = default;
};

// Turns the newest picture into a frame whenever the network has room for one.
// Older pictures are left out before they are encoded, so nothing waits in line.
// Uses the best codec that this computer has.
class Sender {
public:
  // onFrame is called on another thread when there is something to take.
  Sender(const Quality& quality, std::function<void()> onFrame);
  ~Sender();
  Sender(Sender&&) noexcept;
  Sender& operator=(Sender&&) noexcept;

  // From any thread.
  void show(Picture picture);
  // Whether to rather show smaller pictures sooner, than sharp ones later.
  void hurry(bool on);
  // The next frame is a whole one.
  void sendWhole();
  struct Made {
    Frame frame;
    // When the picture was given to show. Nothing if it only makes the one before
    // sharper.
    std::optional<std::chrono::steady_clock::time_point> shown;
  };
  [[nodiscard]] std::optional<Made> take();
  // When the newest picture was given to show, if it was also taken. Nothing while one is still
  // on its way, or there was none.
  [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> tookAllSince() const;
  // How fast the network is, and how much of what was taken is still here. Call
  // it often, because frames are only made when this says that there is room.
  // There is none at 0 bytes per second.
  void setRoom(double bytesPerSecond, std::size_t unsent);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace video
