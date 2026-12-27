#pragma once

#include <input/injector.hpp>

namespace input {

// Only gets what makes a difference. Nothing goes up that is not down.
struct Injector::Native {
  virtual ~Native() = default;
  virtual void move(double x, double y, const std::set<Button>& held) = 0;
  virtual void button(Button button, bool down, int clicks) = 0;
  virtual void scroll(int right, int down, bool smooth) = 0;
  virtual void key(int code, Key key, bool down, bool repeats) = 0;
  // Neither lines nor tabs, and never empty.
  virtual void write(const std::string&) {}
  // A key between two of these, so it must not overtake any letters.
  virtual void tapWhileWriting(const int code, const Key key) {
    this->key(code, key, true, false);
    this->key(code, key, false, false);
  }
  virtual void pinch(Phase, double) {}
  [[nodiscard]] virtual bool isAllowed() const { return true; }

  static std::unique_ptr<Native> make();
};

} // namespace input
