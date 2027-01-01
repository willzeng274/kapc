#include <session/screen_host.hpp>

#include "send.hpp"

#include <desktop/power.hpp>
#include <journal/journal.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <limits>
#include <string>
#include <tuple>

namespace session {
namespace {

using namespace std::chrono_literals;

// The rest is for sound, the clipboard and repeating what gets lost.
constexpr double kVideoShare = 0.9;
// The other computer says how many it wants, but nobody sees more than this.
constexpr int kMostPerSecond = 120;
constexpr int kFewestPerSecond = 1;
constexpr int kSmallest = 16; // Encoders cannot make smaller ones.

video::Quality toQuality(const Watch& watch) {
  const int perSecond = std::clamp<int>(watch.per_second, kFewestPerSecond, kMostPerSecond);
  return {
      .largest = {std::max<int>(watch.widest, kSmallest), std::max<int>(watch.highest, kSmallest)},
      .perSecond = perSecond,
      .leastPerSecond = std::clamp<int>(watch.least_per_second, kFewestPerSecond, perSecond)};
}

// Capture ends when the screen sleeps or changes, and often works again soon.
constexpr auto kTryAgainAfter = 1s;
// With a limit, this much of it may be used at once, for example for a whole frame.
constexpr auto kAtOnce = 1s;
// How often to look whether the network has room again while it is busy.
constexpr auto kLookAgainAfter = 1ms;

// Frames that may be waiting to be shown at the viewer. One is being decoded, and the
// next is ready.
constexpr int kMostWaiting = 2;
// Without any word from the viewer for this long, it may be stuck. The network alone can
// pause for some tenths of a second.
constexpr auto kMostSilence = 500ms;

} // namespace

struct ScreenHost::Watched {
  struct {
    net::Time at{};
    double bytesPerSecond{};
  } room; // What the viewer was told about it.
  Watched(const Watch& watch, const std::function<void()>& wake)
      : number{watch.number}, screen{watch.screen},
        most{watch.most == 0 ? std::numeric_limits<double>::infinity() : watch.most},
        quality{toQuality(watch)}, prefer{watch.prefer}, sender{quality, wake} {}

  const std::uint32_t number;
  const std::uint32_t screen;
  const double most;
  const video::Quality quality;
  const Rather prefer;
  video::Sender sender;
  std::atomic<bool> ended{true}; // It did not start yet.
  std::atomic<int> failed{};     // So often in a row.
  bool toldDark{};
  net::Time startAt{};
  // When the pictures of the frames that are not done yet were taken.
  std::deque<std::optional<net::Time>> notDone;
  int waiting{}; // Of those, at the viewer.
  std::chrono::microseconds delay{};
  // When everything so far would have been sent at the limit of the viewer.
  net::Time paidUntil{};
  // Someone who wants to hear when the screen is calm.
  struct Settling {
    std::uint32_t number{};
    std::chrono::milliseconds calm{};
    net::Time since{};
    net::Time until{};
  };
  std::optional<Settling> settling;
  std::shared_ptr<Pictures> pictures; // Last, because it uses the others.

  void hurry(const bool isControlled) {
    sender.hurry(prefer == Rather::fast || (prefer == Rather::either && isControlled));
  }

  void startAgain() {
    ended = true;
    startAt = {};
  }
};

ScreenHost::ScreenHost(std::function<void()> wake, Take take)
    : wake_{std::move(wake)}, take_{std::move(take)} {}
ScreenHost::~ScreenHost() = default;

std::shared_ptr<ScreenHost::Pictures>
ScreenHost::takeFromScreen(const Wanted& wanted, video::Capture::OnPicture onPicture) {
  desktop::turnScreenOn(); // There are no pictures while it is off.
  struct FromScreen final : Pictures {
    video::Capture capture;
    explicit FromScreen(video::Capture taking) : capture{std::move(taking)} {}
    bool showPointer(const bool shows) override { return capture.showPointer(shows); }
  };
  return std::make_shared<FromScreen>(
      video::Capture{wanted.screen, wanted.withPointer, wanted.perSecond, std::move(onPicture)});
}

void ScreenHost::tellScreens(const std::vector<video::Screen>& screens, net::Link& link) {
  std::vector<Place> places;
  std::string names;
  for (const auto& screen : screens) {
    places.push_back({.id = screen.id,
                      .left = screen.left,
                      .top = screen.top,
                      .width = static_cast<std::uint32_t>(screen.place.width),
                      .height = static_cast<std::uint32_t>(screen.place.height),
                      .pixels_wide = static_cast<std::uint32_t>(screen.pixels.width),
                      .pixels_high = static_cast<std::uint32_t>(screen.pixels.height)});
    names += screen.name + "\n";
  }
  send(Screens{.places = places, .names = names}, net::Stream::control, link);
  // It may have another size now.
  if (watched_) {
    watched_->startAgain();
  }
}

void ScreenHost::stop() {
  watched_.reset();
}

void ScreenHost::allow(const bool on) {
  if (std::exchange(isAllowed_, on) != on && watched_) {
    watched_->pictures.reset();
    watched_->failed = 0;
    watched_->toldDark = false;
    watched_->startAgain();
  }
}

void ScreenHost::pause(const bool on) {
  if (std::exchange(isPaused_, on) != on && watched_) {
    watched_->pictures.reset();
    watched_->startAgain();
  }
}

void ScreenHost::showPointer(const bool shows) {
  if (std::exchange(withPointer_, shows) != shows && watched_ &&
      !(watched_->pictures && watched_->pictures->showPointer(shows))) {
    watched_->startAgain();
  }
}

void ScreenHost::hurry(const bool on) {
  inHurry_ = on;
  if (watched_) {
    watched_->hurry(on);
  }
}

bool ScreenHost::on(const net::ByteView message, net::Link& link, const net::Time now) {
  if (const auto watch = kapb::decode<Watch>(message)) {
    if (!watched_) {
      link.beginToShow(now);
    }
    watched_.reset();
    watched_ = std::make_unique<Watched>(*watch, wake_);
    watched_->hurry(inHurry_);
    return true;
  }
  if (kapb::decode<StopWatching>(message)) {
    watched_.reset();
    return true;
  }
  if (kapb::decode<WantWhole>(message)) {
    if (watched_) {
      watched_->sender.sendWhole();
    }
    return true;
  }
  if (const auto ask = kapb::decode<AskSettled>(message)) {
    if (watched_) {
      watched_->settling = {.number = ask->number,
                            .calm = std::chrono::milliseconds{ask->calm},
                            .since = now,
                            .until = now + std::chrono::milliseconds{ask->most}};
    }
    return true;
  }
  if (const auto done = kapb::decode<Done>(message)) {
    if (watched_) {
      watched_->waiting = done->left;
    }
    if (watched_ && !watched_->notDone.empty()) {
      if (const auto taken = watched_->notDone.front()) {
        // The way back takes about half of the round trip, but sometimes less.
        watched_->delay = std::max(std::chrono::duration_cast<std::chrono::microseconds>(
                                       now - *taken - link.statistics().roundTrip / 2),
                                   std::chrono::microseconds{0});
      }
      watched_->notDone.pop_front();
    }
    return true;
  }
  return false;
}

net::Time ScreenHost::update(net::Link& link, const net::Time now) {
  if (!watched_) {
    return net::Time::max();
  }
  auto& watched = *watched_;
  if (!isAllowed_ && !std::exchange(watched.toldDark, true)) {
    send(StaysDark{.why = WhyDark::not_allowed}, net::Stream::control, link);
  }
  if (!isAllowed_ || isPaused_) {
    static_cast<void>(watched.sender.take()); // It may just have finished one.
    return net::Time::max();
  }
  if (watched.ended && now >= watched.startAt) {
    watched.pictures.reset();
    watched.ended = false;
    watched.startAt = now + kTryAgainAfter;
    watched.pictures = take_({watched.screen, withPointer_, watched.quality.perSecond},
                             [&watched, wake = wake_](auto picture) {
                               if (picture) {
                                 watched.failed = 0;
                                 watched.sender.show(std::move(*picture));
                               } else {
                                 ++watched.failed;
                                 watched.ended = true;
                                 wake();
                               }
                             });
  }
  // Once is normal, for example when the screen gets another size.
  if (const bool isDark = watched.failed > 1; isDark != watched.toldDark) {
    journal::write("capture", {{"works", !isDark}});
    watched.toldDark = isDark;
    if (isDark) {
      send(StaysDark{.why = video::maySeeScreens() ? WhyDark::failed : WhyDark::not_allowed},
           net::Stream::control, link);
    }
  }
  while (const auto made = watched.sender.take()) {
    const auto& frame = made->frame;
    send(Video{.watch = watched.number,
               .codec = frame.codec == video::Codec::h264 ? Codec::h264 : Codec::hevc,
               .whole = frame.whole,
               .delay = static_cast<std::uint32_t>(watched.delay.count()),
               .data = frame.bytes},
         net::Stream::video, link);
    watched.notDone.push_back(made->shown);
    const std::chrono::duration<double> takes{static_cast<double>(frame.bytes.size()) /
                                              watched.most};
    watched.paidUntil =
        std::max(watched.paidUntil, now) + std::chrono::duration_cast<net::Clock::duration>(takes);
  }
  const auto settledAt = tellSettled(link, now); // After the last frame.
  const auto unsent = link.unsent(net::Stream::video);
  const auto statistics = link.statistics();
  const auto [roundTrip, bytesPerSecond, waiting] =
      std::tuple{statistics.roundTrip, statistics.bytesPerSecond, statistics.waiting};
  tellRoom(bytesPerSecond, link, now);
  const auto most = (roundTrip + waiting + kMostSilence) * watched.quality.perSecond / 1s;
  const bool keepsUp =
      watched.waiting < kMostWaiting && watched.notDone.size() < static_cast<std::size_t>(most);
  // The encoder does not promise to stay below the limit.
  const auto mayGoOn = watched.paidUntil - kAtOnce;
  watched.sender.setRoom(
      keepsUp && now >= mayGoOn ? std::min(bytesPerSecond * kVideoShare, watched.most) : 0, unsent);
  auto again = unsent > 0 ? now + kLookAgainAfter : now < mayGoOn ? mayGoOn : net::Time::max();
  again = std::min(again, settledAt);
  return watched.ended ? std::min(again, watched.startAt) : again;
}

void ScreenHost::tellRoom(const double bytesPerSecond, net::Link& link, const net::Time now) {
  // People read it, and it says something about a whole second.
  constexpr auto kTellEvery = std::chrono::seconds{1};
  constexpr double kMuch = 0.2; // The other one only shows it, in steps of about that.
  auto& told = watched_->room;
  if (now < told.at + kTellEvery ||
      std::abs(bytesPerSecond - told.bytesPerSecond) < kMuch * told.bytesPerSecond) {
    return;
  }
  told = {.at = now, .bytesPerSecond = bytesPerSecond};
  send(Room{.kilobits = static_cast<std::uint32_t>(std::lround(bytesPerSecond * 8 / 1000))},
       net::Stream::control, link);
}

net::Time ScreenHost::tellSettled(net::Link& link, const net::Time now) {
  auto& settling = watched_->settling;
  if (!settling) {
    return net::Time::max();
  }
  const auto newest = watched_->sender.tookAllSince();
  const auto calmAt =
      newest ? std::max(*newest, settling->since) + settling->calm : net::Time::max();
  if (const auto at = std::min(calmAt, settling->until); now < at) {
    return at;
  }
  send(Settled{.number = settling->number, .calm = now >= calmAt}, net::Stream::video, link);
  settling.reset();
  return net::Time::max();
}

} // namespace session
