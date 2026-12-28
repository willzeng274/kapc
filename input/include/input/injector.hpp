#pragma once

#include <input/keys.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace input {

enum class Button : std::uint8_t { left = 1, right, middle, back, forward };
enum class Phase : std::uint8_t { begin = 1, change, end };

// Scrolling is counted in 120ths of a step of a mouse wheel, as Windows and
// Wayland do. A trackpad moves by pixels, and a step is as far as this many.
inline constexpr int kScrollStep = 120;
inline constexpr int kPixelsInStep = 40;

// Uses the mouse and the keyboard of this computer, as if someone sat there.
// Lets go of everything when it is destroyed.
class Injector {
public:
  struct Native; // What each system does differently.

  explicit Injector(std::unique_ptr<Native> native);
  // Nothing if this program may not do it.
  [[nodiscard]] static std::optional<Injector> make();
  // False once someone took the permission back.
  [[nodiscard]] bool isAllowed() const;
  ~Injector();
  Injector(Injector&&) noexcept;
  Injector& operator=(Injector&&) noexcept;

  // To a place on the desktop.
  void move(double x, double y);
  // clicks is 2 for the second press of a double click.
  void button(Button button, bool down, int clicks);
  // To the right and down. smooth is for trackpads.
  void scroll(int right, int down, bool smooth);
  // Pressing a key again that is already down repeats it.
  void key(Key key, bool down);
  // UTF-8, whatever keys there are for it. Lines and tabs are pressed as keys.
  void write(const std::string& text);
  // Two fingers moving apart, by a part of the size. Only on macOS.
  void pinch(Phase phase, double larger);
  void releaseAll();
  [[nodiscard]] std::vector<Key> modifiersDown() const;

private:
  std::unique_ptr<Native> native_;
  std::set<Key> keys_;
  std::set<Button> buttons_;
  bool pinching_{};
};

} // namespace input
