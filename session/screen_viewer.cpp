#include <session/screen_viewer.hpp>

#include "send.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <limits>
#include <string>
#include <string_view>

namespace session {
namespace {

video::Size size(const std::uint32_t width, const std::uint32_t height) {
  return {static_cast<int>(width), static_cast<int>(height)};
}

// They are shown as numbers for each second.
constexpr auto kMeasured = std::chrono::seconds{1};

} // namespace

ScreenViewer::ScreenViewer(std::function<void()> wake,
                           std::function<void(video::Picture)> onPicture)
    : wake_{std::move(wake)}, onPicture_{std::move(onPicture)} {}

void ScreenViewer::watch(const Wish& wish, net::Link& link) {
  receiver_.reset();
  dark_ = Dark::no;
  wantsWhole_ = false;
  done_ = 0;
  left_ = 0;
  came_ = 0;
  finished_ = 0;
  settled_.reset();
  receiver_.emplace([this](video::Receiver::Decoded decoded) {
    if (decoded.picture) {
      {
        const std::scoped_lock lock{mutex_};
        statistics_.size = decoded.picture->size();
        statistics_.decoding = decoded.took;
        statistics_.inHardware = decoded.inHardware;
      }
      onPicture_(std::move(*decoded.picture));
    }
    if (decoded.wantsWhole) {
      journal::write("picture_not_readable");
      wantsWhole_ = true;
    }
    ++done_;
    ++finished_;
    --left_;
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
             .prefer = static_cast<session::Rather>(wish.prefer),
             .draws_pointer = wish.drawsPointer},
       net::Stream::control, link);
}

void ScreenViewer::stop(net::Link& link) {
  receiver_.reset();
  send(StopWatching{}, net::Stream::control, link);
}

std::uint32_t ScreenViewer::askSettled(const std::chrono::milliseconds calm,
                                       const std::chrono::milliseconds most, net::Link& link) {
  send(AskSettled{.number = ++asked_,
                  .calm = static_cast<std::uint16_t>(calm.count()),
                  .most = static_cast<std::uint16_t>(most.count())},
       net::Stream::input, link);
  return asked_;
}

std::optional<bool> ScreenViewer::settled(const std::uint32_t number) const {
  const bool isShown = settled_ && settled_->number >= number && finished_ >= settled_->after;
  return isShown ? std::optional{settled_->calm} : std::nullopt;
}

ViewerStatistics ScreenViewer::statistics(const net::Time now) const {
  const std::scoped_lock lock{mutex_};
  auto statistics = statistics_;
  for (const auto& each : arrived_) {
    if (now - each.at <= kMeasured) {
      ++statistics.pictures;
      statistics.bytes += each.bytes;
    }
  }
  return statistics;
}

bool ScreenViewer::on(const net::Stream stream, const net::ByteView message, const net::Time now) {
  if (const auto settled = kapb::decode<Settled>(message)) {
    settled_ = {.number = settled->number, .calm = settled->calm, .after = came_};
    return true;
  }
  if (stream == net::Stream::video) {
    const auto video = kapb::decode<Video>(message);
    if (video && receiver_ && video->watch == number_) {
      dark_ = Dark::no;
      {
        const std::scoped_lock lock{mutex_};
        statistics_.delay = std::chrono::microseconds{video->delay};
        arrived_.push_back({now, video->data.size()});
        while (now - arrived_.front().at > kMeasured) {
          arrived_.pop_front();
        }
      }
      ++left_;
      ++came_;
      receiver_->give(
          {.codec = video->codec == Codec::h264 ? video::Codec::h264 : video::Codec::hevc,
           .whole = video->whole,
           .bytes = {video->data.begin(), video->data.end()}});
    }
    return true;
  }
  if (const auto room = kapb::decode<Room>(message)) {
    const std::scoped_lock lock{mutex_};
    statistics_.room = static_cast<int>(room->kilobits);
    return true;
  }
  if (const auto stays = kapb::decode<StaysDark>(message)) {
    dark_ = stays->why == WhyDark::not_allowed ? Dark::notAllowed : Dark::failed;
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
    const auto left = std::clamp<int>(left_, 0, std::numeric_limits<std::uint16_t>::max());
    send(Done{.left = static_cast<std::uint16_t>(left)}, net::Stream::control, link);
  }
}

} // namespace session
