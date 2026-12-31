#pragma once

#include <input/injector.hpp>

#include <functional>
#include <mutex>

namespace input {

// Only gets what makes a difference. Nothing goes up that is not down.
struct Injector::Native {
  virtual ~Native() = default;
  virtual void move(double x, double y, const std::set<Button>& held) = 0;
  virtual void moveBy(int right, int down, const std::set<Button>& held) = 0;
  virtual void button(Button button, bool down, int clicks) = 0;
  virtual void scroll(int right, int down, bool smooth) = 0;
  virtual void key(int code, Key key, bool down, bool repeats) = 0;
  virtual void setLocks(const Locks&) {}
  // Neither lines nor tabs, and never empty.
  virtual void write(const std::string&) {}
  // A key between two of these, so it must not overtake any letters.
  virtual void tapWhileWriting(const int code, const Key key) {
    this->key(code, key, true, false);
    this->key(code, key, false, false);
  }
  virtual void pinch(Phase, double) {}
  virtual void swipe(const SwipeMove&) {}
  [[nodiscard]] virtual bool isAllowed() const { return true; }

  static std::unique_ptr<Native> make();
};

// Whoever joins while someone is there shares the mouse and the keyboard with them.
class Injector::Seat {
public:
  // Nothing if the system does not allow it.
  std::optional<Injector> join(const std::function<std::unique_ptr<Native>()>& make);

private:
  std::mutex mutex_;
  std::weak_ptr<Hands> hands_;
};

} // namespace input
