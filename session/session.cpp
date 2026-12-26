#include <session/session.hpp>

#include "send.hpp"

#include <algorithm>
#include <variant>

namespace session {

Session::Session(const Parts& parts)
    : said_{parts.said}, host_{parts.wake, parts.take}, viewer_{parts.wake, parts.onPicture},
      control_{parts.makeInjector, parts.look}, sound_{parts.wake, parts.devices} {}

void Session::askToUse(net::Link& link) {
  ours_ = Access::asked;
  send(AskToUse{}, net::Stream::control, link);
}

void Session::stopUsing(net::Link& link) {
  ours_ = Access::none;
  viewer_.stop(link);
  controller_.stop(link);
  sound_.listen(false, link);
  sound_.speak(false);
  send(StopUsing{}, net::Stream::control, link);
}

void Session::stopForThem() {
  host_.stop();
  host_.showPointer(true);
  control_.stop();
  sound_.stopForThem();
}

void Session::answer(const bool allowed, net::Link& link) {
  theirs_ = allowed ? Access::allowed : Access::refused;
  send(MayUse{.allowed = allowed}, net::Stream::control, link);
  allowed ? tellScreens(link) : stopForThem();
}

void Session::setScreens(std::vector<video::Screen> screens, net::Link& link) {
  screens_ = std::move(screens);
  control_.setScreens(screens_);
  if (theirs_ == Access::allowed) {
    tellScreens(link);
  }
}

void Session::tellScreens(net::Link& link) {
  host_.tellScreens(screens_, link);
}

void Session::say(const std::string& text, net::Link& link) {
  send(Say{.text = text}, net::Stream::control, link);
  said_.push_back({.byUs = true, .text = text});
}

bool Session::onGeneral(const net::ByteView message) {
  if (kapb::decode<AskToUse>(message)) {
    theirs_ = Access::asked;
    return true;
  }
  if (kapb::decode<StopUsing>(message)) {
    theirs_ = Access::none;
    stopForThem();
    return true;
  }
  if (const auto may = kapb::decode<MayUse>(message)) {
    ours_ = may->allowed ? Access::allowed : Access::refused;
    return true;
  }
  if (const auto say = kapb::decode<Say>(message)) {
    said_.push_back({.byUs = false, .text = std::string{say->text}});
    return true;
  }
  return false;
}

void Session::on(const net::Event& event, net::Link& link, const net::Time now) {
  if (const auto* const datagram = std::get_if<net::DatagramReceived>(&event)) {
    return sound_.onDatagram(datagram->data, theirs_ == Access::allowed);
  }
  const auto& [stream, message] = std::get<net::MessageReceived>(event);
  // What they do to this computer only counts when they may.
  if (theirs_ == Access::allowed &&
      (host_.on(message, link, now) || control_.on(message, link) || sound_.on(message))) {
    return host_.showPointer(!control_.isControlled());
  }
  if (onGeneral(message) || controller_.on(message) || viewer_.on(stream, message)) {
    return;
  }
  if (clipboard_.on(message)) {
    if (!isSharing()) {
      clipboard_ = {};
    }
    return;
  }
  files_.on(message, link);
}

net::Time Session::update(net::Link& link, const net::Time now) {
  viewer_.update(link);
  controller_.update(link);
  sound_.update(link);
  return std::min({host_.update(link, now), control_.update(link, now), files_.update(link, now)});
}

} // namespace session
