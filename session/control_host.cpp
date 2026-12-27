#include <session/control_host.hpp>

#include "send.hpp"

#include <algorithm>
#include <utility>

namespace session {
namespace {

// No key stays down longer than this after a lost connection. Four checks in that time
// leave room to retransmit lost packets.
constexpr auto kInputLimit = std::chrono::milliseconds{2000};
constexpr auto kCheckInterval = kInputLimit / 4;

constexpr double kWhole = 65536; // One more than the largest place in Move.
constexpr double kMillion = 1e6;
// How often to look whether the pointer looks different. Later than this is seen.
constexpr auto kLookEvery = std::chrono::milliseconds{50};
// Systems do not tell when a permission changes.
constexpr auto kCheckPermissionEvery = std::chrono::seconds{1};

} // namespace

void ControlHost::start(net::Link& link) {
  injector_.reset(); // Release held keys even on a second TakeControl.
  injector_ = make();
  checkedAt_ = net::Time::min();
  expires_ = net::Time::max();
  waiting_ = false;
  blocked_ = false;
  pointer_.reset();
  lookAt_ = {};
  send(Controlled{.allowed = injector_.has_value()}, net::Stream::input, link);
}

void ControlHost::allow(const bool on, net::Link& link) {
  isAllowed_ = on;
  if (!on && injector_) {
    injector_.reset();
    send(Controlled{.allowed = false}, net::Stream::input, link);
  }
  checkPermissionAt_ = {};
}

void ControlHost::pause(const bool on, net::Link& link) {
  if (std::exchange(isPaused_, on) == on) {
    return;
  }
  injector_.reset();
  if (!on && isWanted_) {
    start(link);
  }
}

void ControlHost::checkInput(net::Link& link, const net::Time now) {
  if (now >= expires_) {
    injector_->releaseAll();
    blocked_ = true;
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
      waiting_ = false;
      blocked_ = false;
      expires_ = checkedAt_ + kInputLimit;
    }
    return true;
  }
  if (kapb::decode<TakeControl>(message)) {
    isWanted_ = true;
    if (!isPaused_) {
      start(link);
    }
    return true;
  }
  if (kapb::decode<StopControl>(message)) {
    stop();
    return true;
  }
  if (blocked_) {
    return false;
  }
  if (const auto move = kapb::decode<Move>(message)) {
    const auto screen = std::ranges::find(screens_, move->screen, &video::Screen::id);
    if (injector_ && screen != screens_.end()) {
      injector_->move(screen->left + move->x / kWhole * screen->place.width,
                      screen->top + move->y / kWhole * screen->place.height);
    }
    return true;
  }
  if (const auto press = kapb::decode<Press>(message)) {
    if (injector_) {
      injector_->button(static_cast<input::Button>(press->button), press->down, press->clicks);
    }
    return true;
  }
  if (const auto type = kapb::decode<Type>(message)) {
    if (injector_) {
      injector_->key(type->key, type->down);
    }
    return true;
  }
  if (const auto write = kapb::decode<Write>(message)) {
    if (injector_) {
      injector_->write(std::string{write->text});
    }
    return true;
  }
  if (const auto scroll = kapb::decode<Scroll>(message)) {
    if (injector_) {
      injector_->scroll(scroll->right, scroll->down, scroll->smooth);
    }
    return true;
  }
  if (const auto pinch = kapb::decode<Pinch>(message)) {
    if (injector_) {
      injector_->pinch(static_cast<input::Phase>(pinch->phase), pinch->larger / kMillion);
    }
    return true;
  }
  return false;
}

void ControlHost::checkPermission(net::Link& link) {
  if (injector_ && !injector_->isAllowed()) {
    injector_.reset();
    send(Controlled{.allowed = false}, net::Stream::input, link);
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
  if (now >= lookAt_) {
    lookAt_ = now + kLookEvery;
    auto pointer = look_();
    if (pointer && pointer != pointer_) {
      send(Pointer{.width = static_cast<std::uint16_t>(pointer->width),
                   .height = static_cast<std::uint16_t>(pointer->height),
                   .left = static_cast<std::uint16_t>(pointer->left),
                   .top = static_cast<std::uint16_t>(pointer->top),
                   .scale = static_cast<std::uint8_t>(pointer->scale),
                   .pixels = std::as_bytes(std::span{pointer->pixels})},
           net::Stream::control, link);
      pointer_ = std::move(pointer);
    }
  }
  return std::min({lookAt_, expires_, checkPermissionAt_});
}

} // namespace session
