#include <input/native.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <mutex>
#include <utility>

namespace input {

struct Injector::Hands {
  explicit Hands(std::unique_ptr<Native> made) : native{std::move(made)} {}

  std::mutex mutex; // Some use it from a thread of their own.
  std::unique_ptr<Native> native;
  std::multiset<Key> keys;
  std::multiset<Button> buttons;
  double right{}; // Moved, but less than a step.
  double down{};

  // Once for each.
  [[nodiscard]] std::set<Button> held() const { return {buttons.begin(), buttons.end()}; }
};

Injector::Injector(std::unique_ptr<Native> native)
    : hands_{std::make_shared<Hands>(std::move(native))} {}
Injector::Injector(std::shared_ptr<Hands> hands) : hands_{std::move(hands)} {}
Injector::~Injector() {
  if (hands_) {
    releaseAll();
  }
}
Injector::Injector(Injector&&) noexcept = default;
Injector& Injector::operator=(Injector&& other) noexcept {
  Injector before{std::move(*this)}; // Lets go of what it holds down.
  hands_ = std::move(other.hands_);
  keys_ = std::move(other.keys_);
  buttons_ = std::move(other.buttons_);
  pinching_ = std::exchange(other.pinching_, false);
  swiping_ = std::exchange(other.swiping_, std::nullopt);
  return *this;
}

std::optional<Injector> Injector::Seat::join(const std::function<std::unique_ptr<Native>()>& make) {
  const std::scoped_lock lock{mutex_};
  if (auto hands = hands_.lock(); hands && hands->native->isAllowed()) {
    return Injector{std::move(hands)};
  }
  auto native = make();
  if (!native) {
    return std::nullopt;
  }
  Injector first{std::move(native)};
  hands_ = first.hands_;
  return first;
}

std::optional<Injector> Injector::make() {
  static Seat seat;
  return seat.join(Native::make);
}

bool Injector::isAllowed() const {
  return hands_->native->isAllowed();
}

void Injector::move(const double x, const double y) {
  const std::scoped_lock lock{hands_->mutex};
  hands_->native->move(x, y, hands_->held());
}

void Injector::moveBy(const double right, const double down) {
  const std::scoped_lock lock{hands_->mutex};
  // Whole steps, with the rest for the next time.
  const auto step = [](double& rest, const double by) {
    rest += by;
    const auto whole = std::trunc(rest);
    rest -= whole;
    return static_cast<int>(whole);
  };
  const int stepRight = step(hands_->right, right);
  const int stepDown = step(hands_->down, down);
  if (stepRight != 0 || stepDown != 0) {
    hands_->native->moveBy(stepRight, stepDown, hands_->held());
  }
}

void Injector::button(const Button button, const bool down, const int clicks) {
  if (down ? !buttons_.insert(button).second : buttons_.erase(button) == 0) {
    return;
  }
  const std::scoped_lock lock{hands_->mutex};
  auto& all = hands_->buttons;
  if (down) {
    all.insert(button);
  } else {
    all.erase(all.find(button));
  }
  // There is only one mouse, so while one holds a button, that of another does nothing.
  if (all.count(button) == (down ? 1 : 0)) {
    hands_->native->button(button, down, clicks);
  }
}

void Injector::scroll(const int right, const int down, const bool smooth) {
  const std::scoped_lock lock{hands_->mutex};
  hands_->native->scroll(right, down, smooth);
}

void Injector::key(const Key key, const bool down) {
  const auto code = toCode(key);
  const bool changes = down ? keys_.insert(key).second : keys_.erase(key) > 0;
  const bool repeats = !changes && down && !isModifier(key) && key != kCapsLock;
  const std::scoped_lock lock{hands_->mutex};
  auto& all = hands_->keys;
  if (changes && down) {
    all.insert(key);
  } else if (changes) {
    all.erase(all.find(key));
  }
  // The letter of a second one counts, although the key is down already.
  const bool isHeldByOthers = all.count(key) > (down ? 1 : 0);
  const bool counts = changes && (!isHeldByOthers || (down && !isModifier(key)));
  if (code && (counts || repeats)) {
    hands_->native->key(*code, key, down, repeats);
  }
}

void Injector::setLocks(const Locks& locks) {
  const std::scoped_lock lock{hands_->mutex};
  hands_->native->setLocks(locks);
}

void Injector::write(const std::string& text) {
  constexpr Key kReturn = 0x70028;
  constexpr Key kTab = 0x7002B;
  const std::scoped_lock lock{hands_->mutex};
  std::string letters;
  const auto finish = [&] {
    if (!letters.empty()) {
      hands_->native->write(std::exchange(letters, {}));
    }
  };
  for (const char each : text) {
    if (each == '\n' || each == '\t') {
      finish();
      const Key key = each == '\n' ? kReturn : kTab;
      if (const auto code = toCode(key)) {
        hands_->native->tapWhileWriting(*code, key);
      }
    } else if (each != '\r') {
      letters += each;
    }
  }
  finish();
}

void Injector::pinch(const Phase phase, const double larger) {
  const std::scoped_lock lock{hands_->mutex};
  // One that begins twice lost its end, and one that never began means nothing.
  if (phase == Phase::begin && pinching_) {
    hands_->native->pinch(Phase::end, 0);
  } else if (phase != Phase::begin && !pinching_) {
    return;
  }
  pinching_ = phase != Phase::end;
  hands_->native->pinch(phase, larger);
}

void Injector::swipe(const SwipeMove& move) {
  const std::scoped_lock lock{hands_->mutex};
  if (move.phase == SwipeMove::Phase::begin) {
    if (swiping_) { // It lost its end. Back to where it was, so that nothing stays half open.
      hands_->native->swipe({.phase = SwipeMove::Phase::end, .isVertical = swiping_->isVertical});
    }
    swiping_ = move;
  } else if (!swiping_ || swiping_->isVertical != move.isVertical) {
    return;
  }
  hands_->native->swipe(move);
  if (move.phase == SwipeMove::Phase::end) {
    swiping_.reset();
  }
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
  if (swiping_) {
    swipe({.phase = SwipeMove::Phase::end, .isVertical = swiping_->isVertical});
  }
}

} // namespace input
