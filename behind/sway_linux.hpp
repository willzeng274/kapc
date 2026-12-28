#pragma once

#include <input/injector.hpp>
#include <video/picture.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace behind {

// Where a Sway can be reached. That is a desktop for Wayland which lets programs have a mouse and a
// keyboard of their own, next to those of the person. https://swaywm.org
struct SwayAddress {
  std::string display; // As in WAYLAND_DISPLAY
  std::string socket;  // As in SWAYSOCK
};

class Sway {
public:
  // With a mouse and a keyboard that have this name, as Sway calls them a seat. The usual ones if
  // it is empty. Throws an elements::Problem if there is none.
  Sway(const SwayAddress& address, const std::string& seat);
  ~Sway();
  Sway(const Sway&) = delete;
  Sway& operator=(const Sway&) = delete;

  struct Window {
    std::int64_t id{};
    std::string title{};
    int left{};
    int top{};
    int width{};
    int height{};
    bool isVisible{};
  };
  // The one of a program with that title, or its only one.
  [[nodiscard]] std::optional<Window> find(std::uint32_t process, const std::string& title);
  // Whether the mouse would reach it there, with nothing above it. On the desktop.
  [[nodiscard]] bool isOnTop(const Window& window, double x, double y);
  // Whether what our keyboard types goes there.
  [[nodiscard]] bool hasKeyboard(const Window& window);

  // As in its configuration.
  void run(const std::string& command);
  // As it is on the screen.
  [[nodiscard]] video::Picture picture(const Window& window);

  // On the desktop.
  void move(double x, double y);
  void button(input::Button button, bool down);
  // In 120ths of a step of a mouse wheel.
  void scroll(int right, int down);
  void press(const std::vector<input::Key>& keys);
  void write(const std::string& text);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace behind
