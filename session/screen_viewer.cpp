#include <session/screen_viewer.hpp>

#include "send.hpp"

#include <string>
#include <string_view>

namespace session {
namespace {

video::Size size(const std::uint32_t width, const std::uint32_t height) {
  return {static_cast<int>(width), static_cast<int>(height)};
}

} // namespace

ScreenViewer::ScreenViewer(std::function<void()> wake,
                           std::function<void(video::Picture)> onPicture)
    : wake_{std::move(wake)}, onPicture_{std::move(onPicture)} {}

void ScreenViewer::watch(const Wish& wish, net::Link& link) {
  receiver_.reset();
  wantsWhole_ = false;
  done_ = 0;
  receiver_.emplace([this](std::optional<video::Picture> picture, const bool wantsWhole) {
    if (picture) {
      onPicture_(std::move(*picture));
    }
    if (wantsWhole) {
      wantsWhole_ = true;
    }
    ++done_;
    wake_();
  });
  const auto& quality = wish.quality;
  send(Watch{.number = ++number_,
             .screen = wish.screen,
             .most = wish.mostBytes,
             .widest = static_cast<std::uint16_t>(quality.largest.width),
             .highest = static_cast<std::uint16_t>(quality.largest.height),
             .per_second = static_cast<std::uint8_t>(quality.perSecond),
             .least_per_second = static_cast<std::uint8_t>(quality.leastPerSecond),
             .prefer = static_cast<session::Rather>(wish.prefer)},
       net::Stream::control, link);
}

void ScreenViewer::stop(net::Link& link) {
  receiver_.reset();
  send(StopWatching{}, net::Stream::control, link);
}

bool ScreenViewer::on(const net::Stream stream, const net::ByteView message) {
  if (stream == net::Stream::video) {
    const auto video = kapb::decode<Video>(message);
    if (video && receiver_ && video->watch == number_) {
      delay_ = std::chrono::microseconds{video->delay};
      receiver_->give(
          {.codec = video->codec == Codec::h264 ? video::Codec::h264 : video::Codec::hevc,
           .whole = video->whole,
           .bytes = {video->data.begin(), video->data.end()}});
    }
    return true;
  }
  const auto told = kapb::decode<Screens>(message);
  if (!told) {
    return false;
  }
  screens_.clear();
  auto names = told->names;
  for (std::size_t index = 0; index < told->places.size(); ++index) {
    const auto place = told->places[index];
    const auto end = std::min(names.find('\n'), names.size());
    screens_.push_back({.id = place.id,
                        .name = std::string{names.substr(0, end)},
                        .pixels = size(place.pixels_wide, place.pixels_high),
                        .left = place.left,
                        .top = place.top,
                        .place = size(place.width, place.height)});
    names.remove_prefix(std::min(end + 1, names.size()));
  }
  return true;
}

void ScreenViewer::update(net::Link& link) {
  if (wantsWhole_.exchange(false)) {
    send(WantWhole{}, net::Stream::control, link);
  }
  for (auto done = done_.exchange(0); done > 0; --done) {
    send(Done{}, net::Stream::control, link);
  }
}

} // namespace session
