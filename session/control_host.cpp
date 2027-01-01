#include <session/control_host.hpp>

#include "send.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace session {
namespace {

// No key stays down longer than this after a lost connection. Four checks in that time
// leave room to retransmit lost packets.
constexpr auto kInputLimit = std::chrono::milliseconds{2000};
constexpr auto kCheckInterval = kInputLimit / 4;

// Some windows, such as the one of macOS for Touch ID, ignore a press when the pointer only just
// got there, or when it is over at once. The network can take away the time that was in between.
constexpr auto kSettle = std::chrono::milliseconds{30};
// A person is slower than this before a click, and does not have to wait.
constexpr double kJump = 10;
constexpr std::size_t kMostLater = 256; // More than anyone types while this waits.

template <typename... Messages> bool isOneOf(const net::ByteView message) {
  return (kapb::decode<Messages>(message).has_value() || ...);
}

constexpr double kWhole = 65536; // One more than the largest place in Move.
constexpr double kMillion = 1e6;
// Systems do not tell when a permission changes.
constexpr auto kCheckPermissionEvery = std::chrono::seconds{1};

} // namespace

void ControlHost::start(net::Link& link) {
  letGo(); // Release held keys even on a second TakeControl.
  injector_ = make();
  checkedAt_ = net::Time::min();
  expires_ = net::Time::max();
  waiting_ = false;
  isLate_ = false;
  letGo_.clear();
  clicksLeftOut_ = 0;
  tell(link);
}

std::optional<input::Injector> ControlHost::make() const {
  if (!allowed_.mouse && !allowed_.keys) {
    return std::nullopt;
  }
  return apart_ ? makeApart_(*apart_) : make_();
}

void ControlHost::watch(const std::uint32_t id) {
  const auto screen = std::ranges::find(screens_, id, &video::Screen::id);
  const bool isApart = makeApart_ && screen != screens_.end() && screen->isApart;
  const auto next = isApart ? std::optional{id} : std::nullopt;
  if (std::exchange(apart_, next) == next) {
    return;
  }
  place_.reset();
  if (injector_) {
    injector_ = make(); // Lets go of what the other one held.
  }
}

void ControlHost::tell(net::Link& link) const {
  send(Controlled{.allowed = injector_.has_value(), .mouse = allowed_.mouse, .keys = allowed_.keys},
       net::Stream::input, link);
}

void ControlHost::allow(const Allowed allowed, net::Link& link) {
  if (std::exchange(allowed_, allowed) != allowed && injector_) {
    letGo();
    letGo_.clear();
    injector_ = make();
    tell(link);
  }
  checkPermissionAt_ = {};
}

void ControlHost::pause(const bool on, net::Link& link) {
  if (std::exchange(isPaused_, on) == on) {
    return;
  }
  letGo();
  if (!on && isWanted_) {
    start(link);
  }
}

void ControlHost::checkInput(net::Link& link, const net::Time now) {
  if (now >= expires_) {
    std::ranges::copy(injector_->modifiersDown(), std::back_inserter(letGo_));
    injector_->releaseAll();
    later_.clear();
    lateSince_ = isLate_ ? lateSince_ : checkedAt_;
    isLate_ = true;
    waiting_ = false;
    expires_ = net::Time::max();
  }
  if (!waiting_ && (checkedAt_ == net::Time::min() || now - checkedAt_ >= kCheckInterval)) {
    checkedAt_ = now;
    waiting_ = true;
    expires_ = std::min(expires_, now + kInputLimit);
    send(CheckInput{.sequence = ++sequence_}, net::Stream::input, link);
  }
}

bool ControlHost::on(const net::ByteView message, net::Link& link, const net::Time now) {
  if (injector_) {
    checkInput(link, now);
  }
  if (const auto reply = kapb::decode<InputAlive>(message)) {
    if (injector_ && waiting_ && reply->sequence == sequence_) {
      lately_.longest =
          std::max(lately_.longest, std::chrono::duration_cast<std::chrono::microseconds>(
                                        now - (isLate_ ? lateSince_ : checkedAt_)));
      waiting_ = false;
      expires_ = checkedAt_ + kInputLimit;
      if (std::exchange(isLate_, false)) {
        pressAgain();
      }
      if (clicksLeftOut_ > 0) {
        send(ClicksLeftOut{.count = std::exchange(clicksLeftOut_, 0)}, net::Stream::input, link);
      }
    }
    return true;
  }
  if (kapb::decode<TakeControl>(message)) {
    isWanted_ = true;
    moves_ = 0;
    if (!isPaused_) {
      start(link);
    }
    return true;
  }
  if (kapb::decode<StopControl>(message)) {
    stop();
    return true;
  }
  moves_ += isOneOf<Move, MoveBy>(message) ? 1 : 0;
  if (isLate_) {
    return useLate(message, now);
  }
  if (!later_.empty()) {
    if (!isUse(message)) {
      return false;
    }
    later_.emplace_back(message.begin(), message.end());
    return true;
  }
  const auto used = use(message, now);
  if (used == Used::later) {
    later_.emplace_back(message.begin(), message.end());
  }
  return used != Used::no;
}

void ControlHost::pressAgain() {
  for (const auto key : std::exchange(letGo_, {})) {
    injector_->key(key, true);
  }
}

bool ControlHost::useLate(const net::ByteView message, const net::Time now) {
  if (const auto press = kapb::decode<Press>(message)) {
    clicksLeftOut_ += press->down ? 1 : 0;
    lately_.clicksLeftOut += press->down ? 1 : 0;
    return true;
  }
  if (isOneOf<Scroll, Pinch, Swipe, MoveBy>(message)) {
    return true;
  }
  if (!isUse(message)) {
    return false;
  }
  const auto type = kapb::decode<Type>(message);
  if (type && !type->down && std::erase(letGo_, type->key) > 0) {
    return true; // It is up already.
  }
  if (injector_ && !kapb::decode<Move>(message)) {
    pressAgain();
  }
  static_cast<void>(use(message, now));
  return true;
}

bool ControlHost::isUse(const net::ByteView message) {
  return isOneOf<Move, MoveBy, Press, Type, Locks, Write, Scroll, Pinch, Swipe>(message);
}

void ControlHost::letGoOfKeys() {
  later_.clear();
  if (injector_) {
    injector_->releaseAll();
  }
}

void ControlHost::useLater(const net::Time now) {
  while (!later_.empty()) {
    if (use(later_.front(), now) == Used::later) {
      return;
    }
    later_.pop_front();
  }
}

bool ControlHost::isAllowed(const net::ByteView message) const {
  return isOneOf<Type, Locks, Write>(message) ? allowed_.keys : allowed_.mouse;
}

ControlHost::Used ControlHost::use(const net::ByteView message, const net::Time now) {
  if (isUse(message) && !isAllowed(message)) {
    return Used::yes; // As far as this computer lets it.
  }
  const auto used = useNow(message, now);
  if (used == Used::yes) {
    ++lately_.used;
    usedAt_ = now;
  }
  return used;
}

ControlHost::Used ControlHost::useNow(const net::ByteView message, const net::Time now) {
  if (const auto move = kapb::decode<Move>(message)) {
    watch(move->screen);
    const auto screen = std::ranges::find(screens_, move->screen, &video::Screen::id);
    if (injector_ && screen != screens_.end()) {
      const double x = screen->left + move->x / kWhole * screen->place.width;
      const double y = screen->top + move->y / kWhole * screen->place.height;
      if (!place_ || std::hypot(x - place_->first, y - place_->second) > kJump) {
        settledAt_ = now + kSettle;
      }
      place_ = {x, y};
      movedAt_ = now;
      injector_->move(x, y);
    }
    return Used::yes;
  }
  if (const auto move = kapb::decode<MoveBy>(message)) {
    if (injector_) {
      constexpr double kPart = 256; // Of a pixel, as they are sent.
      place_.reset();               // Only the program that holds it knows.
      movedAt_ = now;
      injector_->moveBy(move->right / kPart, move->down / kPart);
    }
    return Used::yes;
  }
  if (const auto press = kapb::decode<Press>(message)) {
    if (now < settledAt_ && later_.size() < kMostLater) {
      return Used::later;
    }
    if (injector_) {
      injector_->button(static_cast<input::Button>(press->button), press->down, press->clicks);
      settledAt_ = now + kSettle;
    }
    return Used::yes;
  }
  if (const auto type = kapb::decode<Type>(message)) {
    if (injector_) {
      injector_->key(type->key, type->down);
    }
    return Used::yes;
  }
  if (const auto locks = kapb::decode<Locks>(message)) {
    if (injector_) {
      injector_->setLocks({.caps = locks->caps, .num = locks->num});
    }
    return Used::yes;
  }
  if (const auto write = kapb::decode<Write>(message)) {
    if (injector_) {
      injector_->write(std::string{write->text});
    }
    return Used::yes;
  }
  if (const auto scroll = kapb::decode<Scroll>(message)) {
    if (injector_) {
      injector_->scroll(scroll->right, scroll->down, scroll->smooth);
    }
    return Used::yes;
  }
  if (const auto pinch = kapb::decode<Pinch>(message)) {
    if (injector_) {
      injector_->pinch(static_cast<input::Phase>(pinch->phase), pinch->larger / kMillion);
    }
    return Used::yes;
  }
  if (const auto swipe = kapb::decode<Swipe>(message)) {
    if (injector_) {
      injector_->swipe({.phase = static_cast<input::SwipeMove::Phase>(swipe->phase),
                        .isVertical = swipe->vertical,
                        .way = swipe->way / kMillion,
                        .speed = swipe->speed / kMillion});
    }
    return Used::yes;
  }
  return Used::no;
}

void ControlHost::checkPermission(net::Link& link) {
  if (injector_ && !injector_->isAllowed()) {
    letGo();
    tell(link);
  } else if (!injector_ && make()) {
    start(link);
  }
}

net::Time ControlHost::update(net::Link& link, const net::Time now) {
  if (!isWanted_ || isPaused_) {
    return net::Time::max();
  }
  if (now >= checkPermissionAt_) {
    checkPermissionAt_ = now + kCheckPermissionEvery;
    checkPermission(link);
  }
  if (!injector_) {
    return checkPermissionAt_;
  }
  checkInput(link, now);
  useLater(now);
  return std::min({expires_, checkPermissionAt_, later_.empty() ? net::Time::max() : settledAt_});
}

} // namespace session
