#pragma once

#include "apple.hpp"

#include <functional>
#include <set>

namespace input {

// Reads events of macOS as keys that go down and up.
class KeyReader {
public:
  using OnKey = std::function<void(Key key, bool down)>;

  explicit KeyReader(OnKey onKey) : onKey_{std::move(onKey)} {}
  // False if it is not about a key.
  bool read(CGEventType type, CGEventRef event);

private:
  void addModifiers(CGEventFlags flags);

  OnKey onKey_;
  std::set<Key> held_; // The modifiers of which we saw that they went down.
  // Those that a key came with, although nothing told that they went down. They were
  // held before, or another program types. They last as long as that key.
  std::set<Key> added_;
};

} // namespace input
