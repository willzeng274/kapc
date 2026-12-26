#include <session/screen_viewer.hpp>

#include <session.hpp>

#include <string>
#include <string_view>

namespace session {
namespace {

void sendControl(const auto& message, net::Link& link) {
  net::Bytes bytes;
  if (kapb::encode(message, bytes)) {
    link.send(net::Stream::control, bytes);
  }
}

video::Size size(const std::uint32_t width, const std::uint32_t height) {
  return {static_cast<int>(width), static_cast<int>(height)};
}

} // namespace

ScreenViewer::ScreenViewer(std::function<void()> wake,
                           std::function<void(video::Picture)> onPicture)
    : wake_{std::move(wake)}, onPicture_{std::move(onPicture)} {}

void ScreenViewer::watch(const std::uint32_t screen, net::Link& link) {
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
  sendControl(Watch{.number = ++number_, .screen = screen}, link);
}

void ScreenViewer::stop(net::Link& link) {
  receiver_.reset();
  sendControl(StopWatching{}, link);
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
    sendControl(WantWhole{}, link);
  }
  for (auto done = done_.exchange(0); done > 0; --done) {
    sendControl(Done{}, link);
  }
}

} // namespace session
