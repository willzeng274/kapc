#include <session/control_host.hpp>

#include "send.hpp"

#include <algorithm>
#include <utility>

namespace session {
namespace {

constexpr double kWhole = 65536; // One more than the largest place in Move.
constexpr double kMillion = 1e6;
// How often to look whether the pointer looks different. Later than this is seen.
constexpr auto kLookEvery = std::chrono::milliseconds{50};

} // namespace

void ControlHost::start(net::Link& link) {
  injector_ = make_();
  pointer_.reset();
  lookAt_ = {};
  send(Controlled{.allowed = injector_.has_value()}, net::Stream::input, link);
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

bool ControlHost::on(const net::ByteView message, net::Link& link) {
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

net::Time ControlHost::update(net::Link& link, const net::Time now) {
  if (!injector_) {
    return net::Time::max();
  }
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
  return lookAt_;
}

} // namespace session
