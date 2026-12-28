#include "native.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace input {

Injector::Injector(std::unique_ptr<Native> native) : native_{std::move(native)} {}
Injector::~Injector() {
  if (native_) {
    releaseAll();
  }
}
Injector::Injector(Injector&&) noexcept = default;
Injector& Injector::operator=(Injector&&) noexcept = default;

std::optional<Injector> Injector::make() {
  auto native = Native::make();
  return native ? std::optional{Injector{std::move(native)}} : std::nullopt;
}

bool Injector::isAllowed() const {
  return native_->isAllowed();
}

void Injector::move(const double x, const double y) {
  native_->move(x, y, buttons_);
}

void Injector::button(const Button button, const bool down, const int clicks) {
  if (down ? buttons_.insert(button).second : buttons_.erase(button) > 0) {
    native_->button(button, down, clicks);
  }
}

void Injector::scroll(const int right, const int down, const bool smooth) {
  native_->scroll(right, down, smooth);
}

void Injector::key(const Key key, const bool down) {
  const auto code = toCode(key);
  const bool changes = down ? keys_.insert(key).second : keys_.erase(key) > 0;
  const bool repeats = !changes && down && !isModifier(key) && key != kCapsLock;
  if (code && (changes || repeats)) {
    native_->key(*code, key, down, repeats);
  }
}

void Injector::write(const std::string& text) {
  constexpr Key kReturn = 0x70028;
  constexpr Key kTab = 0x7002B;
  std::string letters;
  const auto finish = [&] {
    if (!letters.empty()) {
      native_->write(std::exchange(letters, {}));
    }
  };
  for (const char each : text) {
    if (each == '\n' || each == '\t') {
      finish();
      const Key key = each == '\n' ? kReturn : kTab;
      if (const auto code = toCode(key)) {
        native_->tapWhileWriting(*code, key);
      }
    } else if (each != '\r') {
      letters += each;
    }
  }
  finish();
}

void Injector::pinch(const Phase phase, const double larger) {
  // One that begins twice lost its end, and one that never began means nothing.
  if (phase == Phase::begin && pinching_) {
    native_->pinch(Phase::end, 0);
  } else if (phase != Phase::begin && !pinching_) {
    return;
  }
  pinching_ = phase != Phase::end;
  native_->pinch(phase, larger);
}

std::vector<Key> Injector::modifiersDown() const {
  std::vector<Key> down;
  std::ranges::copy_if(keys_, std::back_inserter(down), isModifier);
  return down;
}

void Injector::releaseAll() {
  while (!keys_.empty()) {
    key(*keys_.begin(), false);
  }
  while (!buttons_.empty()) {
    button(*buttons_.begin(), false, 1);
  }
  pinch(Phase::end, 0);
}

} // namespace input
