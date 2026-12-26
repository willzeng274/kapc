#pragma once

#include "../node.hpp"
#include "keyboard.hpp"
#include "window.hpp"

#include <memory>
#include <mutex>
#include <optional>

namespace app {

// Shows the screen of another computer, and uses its mouse and keyboard.
class SessionWindow {
public:
  // onRelease is called on any thread when the user wants the keyboard back.
  SessionWindow(Node& node, const Computer& computer, bool listens,
                std::function<void()> onRelease);
  ~SessionWindow();

  [[nodiscard]] Window& window() { return window_; }
  // From any thread.
  void show(video::Picture picture);
  void update(const Computer& computer);
  // The user wants the keyboard back.
  void release();
  void handle(const SDL_Event& event);
  void draw();
  // There is a new picture, or something moves.
  [[nodiscard]] bool needsDrawing();

private:
  void drawBar();
  void drawPicture();
  void applyUse();
  void updateGrab();
  void showPointer();
  // Where the picture is, in units of the mouse.
  [[nodiscard]] SDL_FRect place() const;
  void move(float x, float y);

  Node& node_;
  Computer computer_;
  Use use_;
  Window window_;
  Keyboard keyboard_;
  bool overPicture_{};
  bool overBar_{};
  bool staysOpen_{};
  Uint64 seenAt_{};

  std::mutex mutex_; // For the next one.
  std::optional<video::Picture> next_;
  std::optional<video::Picture> shown_;
  SDL_Texture* texture_{};
  std::shared_ptr<const desktop::Pointer> pointer_;
  SDL_Cursor* cursor_{};
};

} // namespace app
