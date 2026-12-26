#include <session/control_host.hpp>

#include "send.hpp"

#include <algorithm>

namespace session {
namespace {

constexpr double kWhole = 65536; // One more than the largest place in Move.
constexpr double kMillion = 1e6;

} // namespace

bool ControlHost::on(const net::ByteView message, net::Link& link) {
  if (kapb::decode<TakeControl>(message)) {
    injector_ = make_();
    send(Controlled{.allowed = injector_.has_value()}, net::Stream::input, link);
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

} // namespace session
