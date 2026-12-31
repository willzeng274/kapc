#pragma once

#include <input/keys.hpp>
#include <input/swipe.hpp>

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

struct Locks {
  bool caps{};
  bool num{};
  bool operator==(const Locks&) const = default;
};
// Of the keyboard of this computer. A Mac has no Num Lock, and its numbers are always numbers.
// Nothing on Linux, where only the keys that come to a window say it.
[[nodiscard]] std::optional<Locks> currentLocks();

// Uses the mouse and the keyboard of this computer, as if someone sat there. Several at the same
// time are like several keyboards on one computer: Shift of one counts for all, and what two hold
// down only comes up once both let go. Lets go of everything when it is destroyed.
class Injector {
public:
  struct Native; // What each system does differently.
  class Seat;    // Of one computer, for all who use it.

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
  // From wherever it is. Games that hold the pointer only see this.
  void moveBy(double right, double down);
  // clicks is 2 for the second press of a double click.
  void button(Button button, bool down, int clicks);
  // To the right and down. smooth is for trackpads.
  void scroll(int right, int down, bool smooth);
  // Pressing a key again that is already down repeats it.
  void key(Key key, bool down);
  // Does nothing for one that is so already, or where the system does not say how it is.
  void setLocks(const Locks& locks);
  // UTF-8, whatever keys there are for it. Lines and tabs are pressed as keys.
  void write(const std::string& text);
  // Two fingers moving apart, by a part of the size. Only on macOS.
  void pinch(Phase phase, double larger);
  // Several fingers, for all windows or the next desktop. Only on macOS before 27.
  void swipe(const SwipeMove& move);
  void releaseAll();
  [[nodiscard]] std::vector<Key> modifiersDown() const;

private:
  struct Hands; // What all of them do.
  explicit Injector(std::shared_ptr<Hands> hands);

  std::shared_ptr<Hands> hands_;
  std::set<Key> keys_; // Only what this one holds down.
  std::set<Button> buttons_;
  bool pinching_{};
  std::optional<SwipeMove> swiping_{};
};

} // namespace input
