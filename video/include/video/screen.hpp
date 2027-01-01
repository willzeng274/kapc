#pragma once

#include <video/picture.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace video {

struct Screen {
  std::uint32_t id{};
  std::string name;
  Size pixels;
  // Where it is on the desktop, in the units that the mouse uses.
  int left{};
  int top{};
  Size place;
  // Of a device with a mouse and keyboard of its own, such as a phone that is connected.
  bool isApart{};
  bool operator==(const Screen&) const = default;
};

// The main one is first.
[[nodiscard]] std::vector<Screen> screens();

// Takes a picture of a screen whenever something on it changes.
// Whether the system lets this program see the screens. macOS only starts to do that
// after the program was started again.
[[nodiscard]] bool maySeeScreens();

// A window as it is now, also if others are above it. Nothing if there is none, or this program may
// not look at it. Waits for the system, for a few seconds at most. Only on macOS.
[[nodiscard]] std::optional<Picture> pictureOfWindow(std::uint32_t window);

class Capture {
public:
  // Gets every new picture, on another thread. Nothing means that it ended, for
  // example because the screen is gone or this program may not look at it.
  using OnPicture = std::function<void(std::optional<Picture>)>;

  Capture(std::uint32_t screen, bool withPointer, int mostPerSecond, OnPicture onPicture);
  // False if this system only does that from the start.
  bool showPointer(bool shows);
  // Waits for onPicture, which is not called afterwards.
  ~Capture();
  Capture(Capture&&) noexcept;
  Capture& operator=(Capture&&) noexcept;

private:
  struct State;
  std::shared_ptr<State> state_;
};

} // namespace video
