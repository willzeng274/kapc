#include <session/pointer_share.hpp>

#include "send.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>

namespace session {
namespace {

using namespace std::chrono_literals;

constexpr double kWhole = 65536; // One more than the largest place.
// How often to look whether it looks different. Later than this is seen.
constexpr auto kLookEvery = 50ms;
// While someone else moves it, as often as most screens show a picture.
constexpr auto kFollowEvery = 16ms;
// The system takes a moment to put it where it should be.
constexpr auto kSettle = 100ms;
constexpr double kSamePlace = 2;          // Pixels. Systems round.
constexpr std::size_t kLongestName = 100; // A line.

bool isSeeThrough(const desktop::Pointer& pointer) {
  return std::ranges::all_of(pointer.pixels, [](const auto pixel) { return pixel >> 24 == 0; });
}

bool isAt(const std::optional<PointerHost::Place>& place, const desktop::PointerPlace& pointer) {
  return place && std::hypot(place->first - pointer.x, place->second - pointer.y) <= kSamePlace;
}

} // namespace

void PointerHost::stop() {
  isDrawnThere_ = false;
  startAgain();
}

void PointerHost::startAgain() {
  shape_.reset();
  told_.reset();
  hidAfter_.reset();
  lookAt_ = {};
}

void PointerHost::look(const net::ByteView message) {
  if (const auto watch = kapb::decode<Watch>(message)) {
    const auto screen = std::ranges::find(screens_, watch->screen, &video::Screen::id);
    isApart_ = screen != screens_.end() && screen->isApart;
    // Where the system does not say where it is, it stays in the video.
    isDrawnThere_ = watch->draws_pointer.value_or(false) && (isApart_ || where_().has_value());
    startAgain();
  }
}

void PointerHost::sendShape(const desktop::Pointer& pointer, net::Link& link) {
  if (shape_ == pointer) {
    return;
  }
  send(Pointer{.width = static_cast<std::uint16_t>(pointer.width),
               .height = static_cast<std::uint16_t>(pointer.height),
               .left = static_cast<std::uint16_t>(pointer.left),
               .top = static_cast<std::uint16_t>(pointer.top),
               .scale = static_cast<std::uint8_t>(pointer.scale),
               .pixels = std::as_bytes(std::span{pointer.pixels})},
       net::Stream::control, link);
  shape_ = pointer;
}

net::Time PointerHost::update(const Now& state, net::Link& link, const net::Time now) {
  if (!state.isControlled && !(isDrawnThere_ && state.isWatched)) {
    startAgain();
    return net::Time::max();
  }
  if (isApart_) {
    tell({.isHidden = !state.isControlled, .isTheirs = true, .who = {}}, state.moves, link);
    return net::Time::max();
  }
  const auto place = where_();
  if (now >= lookAt_) {
    lookAt_ = now + kLookEvery;
    const auto shape = look_();
    isHidden_ = shape && isSeeThrough(*shape);
    const bool isNowhere = isHidden_ || (place && place->isHidden);
    if (isNowhere && !isDrawnThere_) {
      // An older computer only understands a shape.
      sendShape({.width = 1, .height = 1, .pixels = {0}}, link);
    } else if (shape && !isNowhere) {
      sendShape(*shape, link);
    }
  }
  if (!isDrawnThere_ || !place) {
    return lookAt_;
  }
  const bool isTheirs = state.isControlled && state.theirs &&
                        (isAt(state.theirs, *place) || now - state.movedAt < kSettle);
  Told next{.isHidden = isHidden_ || place->isHidden, .isTheirs = isTheirs, .who = {}};
  if (!isTheirs) {
    const auto screen = std::ranges::find_if(screens_, [&](const auto& each) {
      return place->x >= each.left && place->x < each.left + each.place.width &&
             place->y >= each.top && place->y < each.top + each.place.height;
    });
    if (screen == screens_.end()) {
      next.isHidden = true;
    } else {
      next.screen = screen->id;
      next.x = static_cast<std::uint16_t>((place->x - screen->left) / screen->place.width * kWhole);
      next.y = static_cast<std::uint16_t>((place->y - screen->top) / screen->place.height * kWhole);
    }
    next.who = isAt(state.others, *place) ? state.who.substr(0, kLongestName) : "";
  }
  if (!next.isHidden) {
    hidAfter_.reset();
  } else if (!hidAfter_) {
    hidAfter_ = state.moves;
  }
  next.staysHidden = hidAfter_ && state.moves > *hidAfter_ && now - state.movedAt >= kSettle;
  // Only the newest place counts, so none waits behind others.
  if (link.unsent(net::Stream::control) == 0) {
    tell(next, state.moves, link);
  }
  return isTheirs ? lookAt_ : std::min(lookAt_, now + kFollowEvery);
}

void PointerHost::tell(const Told& next, const std::uint32_t moves, net::Link& link) {
  if (next != told_) {
    if (!told_ || told_->isHidden != next.isHidden || told_->isTheirs != next.isTheirs) {
      journal::write("pointer", {{"hidden", next.isHidden}, {"theirs", next.isTheirs}});
    }
    send(PointerAt{.screen = next.screen,
                   .x = next.x,
                   .y = next.y,
                   .hidden = next.isHidden,
                   .yours = next.isTheirs,
                   .moves = moves,
                   .who = next.who},
         net::Stream::control, link);
    told_ = next;
  }
}

void PointerGuest::startAgain() {
  shape_.reset();
  seen_.reset();
  moves_ = 0;
  hidAfter_.reset();
}

std::optional<SeenPointer> PointerGuest::seen(const std::uint32_t movesSent) const {
  auto result = seen_;
  if (result && movesSent > moves_) {
    result->isOurs = true; // What was told is from before we moved it.
    // Typing hides it only until then. The answer can take a second on a slow network, and nobody
    // can use a mouse without seeing it. Unless it stayed hidden when it was moved before.
    result->isHidden = result->isHidden && moves_ > hidAfter_;
  }
  return result;
}

bool PointerGuest::on(const net::ByteView message) {
  if (const auto at = kapb::decode<PointerAt>(message)) {
    seen_ = {.screen = at->screen,
             .x = at->x / kWhole,
             .y = at->y / kWhole,
             .isHidden = at->hidden,
             .isOurs = at->yours,
             .who = std::string{at->who}};
    moves_ = at->moves;
    if (!at->hidden) {
      hidAfter_.reset();
    } else if (!hidAfter_) {
      hidAfter_ = at->moves;
    }
    return true;
  }
  if (const auto pointer = kapb::decode<Pointer>(message)) {
    std::vector<std::uint32_t> pixels(std::size_t{pointer->width} * pointer->height);
    const bool fits = pointer->pixels.size() == pixels.size() * sizeof(std::uint32_t) &&
                      pointer->left < pointer->width && pointer->top < pointer->height &&
                      pointer->scale > 0;
    if (fits) {
      std::memcpy(pixels.data(), pointer->pixels.data(), pointer->pixels.size());
      shape_ = {.width = pointer->width,
                .height = pointer->height,
                .left = pointer->left,
                .top = pointer->top,
                .scale = pointer->scale,
                .pixels = std::move(pixels)};
    }
    return true;
  }
  return false;
}

} // namespace session
