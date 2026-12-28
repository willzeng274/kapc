#pragma once

#include <elements/elements.hpp>
#include <input/injector.hpp>
#include <video/picture.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Uses a window where it is, also behind others. The mouse stays where it is, and whatever is in
// front stays there and keeps the keyboard. For what is no element, such as a drawing or a map.
namespace behind {

// In the window, from 0 at its left and top to 1 at its right and bottom.
struct Place {
  double x{};
  double y{};
};

// Windows have the numbers of elements::Reader. Every function throws an elements::Problem if it
// does not work, and returns once the events are sent. Always to be used on the same thread.
class Hands {
public:
  virtual ~Hands() = default;
  [[nodiscard]] virtual video::Picture picture(std::uint32_t window) = 0;
  virtual void click(std::uint32_t window, const Place& at, input::Button button, int times) = 0;
  virtual void drag(std::uint32_t window, const Place& from, const Place& to) = 0;
  // To the right and down, as input::Injector counts it.
  virtual void scroll(std::uint32_t window, const Place& at, int right, int down) = 0;
  // All at once, and then up in the other order.
  virtual void press(std::uint32_t window, const std::vector<input::Key>& keys) = 0;
  virtual void write(std::uint32_t window, const std::string& text) = 0;

  // The ones of this system.
  [[nodiscard]] static std::unique_ptr<Hands> make();
};

} // namespace behind
