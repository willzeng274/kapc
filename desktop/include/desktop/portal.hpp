#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace desktop {

// Whether this desktop uses Wayland, where a program only gets the screen, the mouse and the
// keyboard through the portal of the desktop.
[[nodiscard]] bool usesWayland();

// What the system knows about the session of its user. False if it does not know.
[[nodiscard]] bool isSessionLocked();

// The desktop asks its user once, and remembers the answer for this program. Only on Linux.
// From any thread. See the RemoteDesktop portal in
// https://flatpak.github.io/xdg-desktop-portal/docs
class Portal {
public:
  enum class State : std::uint8_t { closed, asking, open, refused };
  // One of a screen. The numbers are in the units that the mouse uses.
  struct Stream {
    std::uint32_t node{}; // For PipeWire.
    int left{};
    int top{};
    int width{};
    int height{};
    bool operator==(const Stream&) const = default;
  };

  // There is only one, because the desktop would ask for each.
  static Portal& shared();
  ~Portal();

  [[nodiscard]] State state();
  // Whether the user allowed the mouse and the keyboard too. Some desktops have a switch for
  // that next to the screen.
  [[nodiscard]] bool usesInput();
  // Does nothing if that is allowed already, or the user has not answered yet. Returns at once.
  void askForScreen();
  void askForInput();
  [[nodiscard]] std::vector<Stream> streams();
  // Whoever gets it has to close it. Below 0 if that did not work.
  [[nodiscard]] int openPipeWire();

  // On the desktop, as in Stream.
  void move(double x, double y);
  void moveBy(double right, double down);
  // With the numbers of input-event-codes.h.
  void button(int code, bool down);
  void key(int code, bool down);
  // In steps of a wheel, to the right and down.
  void scroll(int right, int down);
  // As a trackpad does.
  void scrollBy(double right, double down);
  // A letter, as X11 numbers them.
  void write(std::uint32_t symbol);

private:
  Portal();
  void ask(bool isInputMissing);
  struct Connection;
  std::unique_ptr<Connection> connection_;
};

} // namespace desktop
