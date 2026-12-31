#include "rate.hpp"

#include <algorithm>
#include <numeric>
#include <utility>
#include <vector>

namespace net {
namespace {

using namespace std::chrono_literals;
using std::chrono::microseconds;

constexpr double perSecond(const double megabits) {
  return megabits * 1e6 / 8;
}

// 4K at 60 fps looks good at a tenth of the most. The least still carries input
// and a slow picture. The first is little enough for a slow network, where too much
// takes seconds to get rid of, and a fast one is found out in less than a second.
constexpr double kFirst = perSecond(5);
constexpr double kLeast = perSecond(0.5);
constexpr double kMost = perSecond(500);

// What is sent and what arrives is measured over this long. Video comes in
// frames, so it takes a few of them.
constexpr auto kWindow = 150ms;
constexpr auto kArrivingWindow = 50ms;

// A queue that is still there after a while is ours. One that builds up fast is
// not worth waiting for. In between is what Wi-Fi does by itself.
constexpr auto kStandingFor = 120ms;
constexpr auto kStanding = 10ms;
// Busy Wi-Fi pauses again and again. A queue that no packet escaped for this long, over
// several pauses, is not only one of them.
constexpr auto kLongStandingFor = 400ms;
// Or some packets escape it, but most wait for this much longer than they usually do. How long
// that is differs, on a busy Wi-Fi it can be 30 ms more than the fastest. Much less than this takes
// the Wi-Fi itself for a queue, and more than twice as much carries little more while the mouse
// gets slow.
constexpr auto kMostlyStanding = 16ms;
// Of fewer packets nobody knows what is usual.
constexpr std::size_t kEnoughForUsual = 10;
constexpr auto kSuddenFor = 30ms;
constexpr auto kSudden = 40ms;
// When nothing arrived for this long the network paused, as Wi-Fi does. What was
// held back then says nothing about how fast it is.
constexpr auto kPause = 40ms;

// A queue that is still there with this much of the rate is someone else's.
constexpr double kLess = 0.5;
// Unless it only takes a moment to empty. Then clearly more arrives than is sent.
constexpr double kDraining = 1.2;
constexpr auto kDrainWindow = 400ms;
// While the queue of someone else grows, nearly all that is sent still arrives. When less than
// this does, the network itself got slow.
constexpr double kKeepsUp = 0.8;
// Then the delay says nothing about what we send. But when as much as may be on its way
// is, and less than this much of the rate arrives, that is all that the network carries.
constexpr auto kCarriedPeriod = 1s;
constexpr double kCarried = 0.75;
constexpr double kAfterFull = 0.95;
constexpr auto kTryEvery = 3s;
constexpr auto kTryFor = 300ms;

// Google Congestion Control uses the same 0.85.
constexpr double kAfterQueue = 0.85;
constexpr double kAfterSomeLost = 0.9;
// Little arrives during a pause of the network, and that is not how fast it is. If it
// really got that slow, the next steps down follow soon.
constexpr double kMostAtOnce = 0.5;
// What was carried lately is a better sign than some delay, which Wi-Fi has by itself. So a delay
// alone, if it is not long, does not lead below this share of it.
constexpr auto kLately = 5s; // Or twice as long.
constexpr double kOfLately = 0.5;
constexpr auto kLongWait = 60ms;
// Wi-Fi loses packets without being full. So only losses count that are this much
// more than twice the usual ones. With many, only what arrived was not too much.
constexpr double kSomeLost = 0.02;
constexpr double kManyLost = 0.1;
// The usual losses are an average over about twenty measurements. When they are
// more than this, it is not only the Wi-Fi.
constexpr double kNewShare = 0.05;
constexpr double kMostUsual = 0.05;
// With fewer, a few unlucky losses in a row look like many. And not in less time
// than kWindow, because that can be one burst of a fast connection.
constexpr std::size_t kEnoughToCountLosses = 250;

// Steps up, at most once per kStep. Fast until the limit is known, careful near
// it, and faster again once it turns out to have moved.
constexpr auto kStep = 50ms;
constexpr double kStepUnknown = 1.25;
constexpr double kStepBelow = 1.1;
constexpr double kStepNear = 1.01;
constexpr double kStepAbove = 1.04;
constexpr double kNearFrom = 0.9;
constexpr double kNearTo = 1.1;
// Only grow while enough of the rate is used. Otherwise nothing was tested. A video
// encoder that may use all of it often makes half of that.
constexpr double kUsed = 0.4;

// Routes change, so the shortest trip is forgotten after one or two of these.
constexpr auto kPeriod = 10s;

// How much faster than the rate a frame goes out, so that the end of it is not
// late. The pauses between frames make up for it. Google Congestion Control uses
// 2.5. But some queues are too short for that, for example that of macOS for Wi-Fi.
constexpr double kMostBurst = 2.5;
constexpr double kLeastBurst = 1.1;
// Each time that few of kEnoughToCountLosses were lost.
constexpr double kBurstStep = 1.01;

// Room for a frame on top of what fits in the cable.
constexpr auto kExtraOnTheWay = 40ms;

} // namespace

Rate::Rate(const Time now)
    : rate_{kFirst}, burst_{kMostBurst}, changedAt_{now}, slowedAt_{now}, latelySince_{now},
      periodStart_{now} {}

void Rate::sent(const std::size_t size, const Time now) {
  sent_.push_back({now, size});
}

void Rate::arrived(const std::size_t size, const Time sent, const TheirTime arrived,
                   const Time now) {
  if (now - lastArrivalAt_ > kPause) {
    resumedAt_ = now;
  }
  lastArrivalAt_ = now;
  arrivals_.push_back({now, sent, arrived, size});
  received_.push_back({now, size});
  ++arrivedCount_;
  const auto trip = std::chrono::duration_cast<microseconds>(arrived - sent.time_since_epoch());
  shortest_ = std::min(shortest_, trip);
}

void Rate::lost() {
  ++lostCount_;
}

void Rate::notLost() {
  lostCount_ -= lostCount_ > 0 ? 1 : 0;
}

void Rate::forgetOld(const Time now) {
  while (!arrivals_.empty() && now - arrivals_.front().seen > kLongStandingFor) {
    arrivals_.pop_front();
  }
  for (auto* const each : {&sent_, &received_}) {
    while (!each->empty() && now - each->front().at > kDrainWindow) {
      each->pop_front();
    }
  }
  carried_ =
      std::max(carried_, sizeOf(received_) / std::chrono::duration<double>{kDrainWindow}.count());
  if (now - carriedSince_ >= kCarriedPeriod) {
    carriedSince_ = now;
    carriedBefore_ = std::exchange(carried_, 0);
  }
  lately_ = std::max(lately_, carried_);
  if (now - latelySince_ >= kLately) {
    latelySince_ = now;
    latelyBefore_ = std::exchange(lately_, 0);
  }
  if (now - periodStart_ >= kPeriod) {
    periodStart_ = now;
    shortestBefore_ = shortest_;
    shortest_ = microseconds::max();
    shortestRoundTrip_ = microseconds::max();
    usualBefore_ = std::exchange(usual_, microseconds::max());
  }
}

double Rate::sizeOf(const std::deque<Sent>& all) {
  return std::accumulate(all.begin(), all.end(), 0.0, [](const double sum, const Sent& each) {
    return sum + static_cast<double>(each.size);
  });
}

microseconds Rate::usualTrip() const {
  std::vector<microseconds> trips;
  trips.reserve(arrivals_.size());
  for (const auto& arrival : arrivals_) {
    trips.push_back(std::chrono::duration_cast<microseconds>(arrival.arrived -
                                                             arrival.sent.time_since_epoch()));
  }
  const auto middle = trips.begin() + static_cast<std::ptrdiff_t>(trips.size() / 2);
  std::ranges::nth_element(trips, middle);
  return *middle;
}

microseconds Rate::shortestTrip(const Time since) const {
  auto shortest = microseconds::max();
  for (auto at = arrivals_.rbegin(); at != arrivals_.rend() && at->seen >= since; ++at) {
    shortest = std::min(shortest, std::chrono::duration_cast<microseconds>(
                                      at->arrived - at->sent.time_since_epoch()));
  }
  return shortest;
}

double Rate::arrivingPerSecond() const {
  const auto last = std::ranges::max(arrivals_, {}, &Arrival::arrived).arrived;
  const auto during = [&](const microseconds window) {
    std::size_t size = 0;
    for (const auto& arrival : arrivals_) {
      size += last - arrival.arrived < window ? arrival.size : 0;
    }
    return static_cast<double>(size) / std::chrono::duration<double>{window}.count();
  };
  // Packets come in bunches, and a window can end up between two of them.
  return std::max(during(kArrivingWindow), during(kWindow));
}

double Rate::carried() const {
  return std::max(carried_, carriedBefore_);
}

double Rate::sendingPerSecond() const {
  std::size_t size = 0;
  for (auto at = sent_.rbegin(); at != sent_.rend() && sent_.back().at - at->at <= kWindow; ++at) {
    size += at->size;
  }
  return static_cast<double>(size) / std::chrono::duration<double>{kWindow}.count();
}

bool Rate::isDraining() const {
  return sizeOf(received_) > kDraining * sizeOf(sent_);
}

bool Rate::keepsUp() const {
  return sizeOf(received_) >= kKeepsUp * sizeOf(sent_);
}

bool Rate::isUsed(const Time now) const {
  return now - heldBackAt_ <= kWindow || sendingPerSecond() >= kUsed * rate_;
}

void Rate::slowTo(const double rate, const Time now) {
  rate_ = std::clamp(rate, kLeast, kMost);
  changedAt_ = now;
  slowedAt_ = now;
  // What is measured from now on belongs to the new rate.
  arrivals_.clear();
}

void Rate::proven(const double bytesPerSecond, const Time now) {
  if (bytesPerSecond <= rate_) {
    return;
  }
  const auto usual = shortestTrip(now - kLongStandingFor);
  *this = Rate{now};
  rate_ = std::min(bytesPerSecond, kMost);
  lately_ = rate_;
  shortest_ = usual;
}

void Rate::lookAtQueue(const microseconds standing, const Time now) {
  if (standing >= kStanding) {
    emptySince_.reset();
    if (isUsed(now) || !keepsUp()) {
      littleSince_.reset();
    } else {
      littleSince_ = littleSince_.value_or(now);
      if (!isShared_ && now - *littleSince_ >= kLongStandingFor) {
        isShared_ = true;
        beganWithLittle_ = true;
        tryAt_ = now + kTryEvery;
      }
    }
    rateAtQueue_ = rateAtQueue_.value_or(rate_);
    if (rate_ > *rateAtQueue_ * kLess || isDraining()) {
      notDrainingSince_.reset();
    } else {
      notDrainingSince_ = notDrainingSince_.value_or(now);
    }
    return;
  }
  // A file pauses a little after each lost packet, and goes on.
  emptySince_ = emptySince_.value_or(now);
  // The delay of a far Wi-Fi changes all the time.
  if (now - *emptySince_ < kDrainWindow) {
    return;
  }
  rateAtQueue_.reset();
  littleSince_.reset();
  notDrainingSince_.reset();
  beganWithLittle_ = false;
  if (std::exchange(isShared_, false) && rateBefore_) {
    limit_ = *std::exchange(rateBefore_, std::nullopt); // That much filled it, all by itself.
    slowTo(limit_ * kAfterQueue, now);
  }
}

void Rate::tryLess(const microseconds roundTrip, const Time now) {
  if (now < tryAt_) {
    return;
  }
  if (rateBefore_) {
    rate_ = *std::exchange(rateBefore_, std::nullopt);
    tryAt_ = now + kTryEvery;
  } else {
    rateBefore_ = rate_;
    rate_ = std::max(rate_ * kLess, kLeast);
    tryAt_ = now + kTryFor + 2 * roundTrip;
  }
  changedAt_ = now;
}

void Rate::update(const microseconds roundTrip, const Time now) {
  forgetOld(now);
  roundTrip_ = roundTrip;
  shortestRoundTrip_ = std::min(shortestRoundTrip_, roundTrip);
  if (arrivals_.empty()) {
    return;
  }
  const auto base = std::min(shortest_, shortestBefore_);
  const auto standing = shortestTrip(now - kStandingFor) - base;
  const auto sudden = shortestTrip(now - kSuddenFor);
  waiting_ = sudden == microseconds::max() ? standing : sudden - base;
  if (shortestTrip(now - kStandingFor) != microseconds::max()) {
    lookAtQueue(standing, now);
  }
  if (isShared_) {
    tryLess(roundTrip, now);
  }

  const auto usually = arrivals_.empty() ? base : usualTrip();
  if (arrivals_.size() >= kEnoughForUsual) {
    usual_ = std::min(usual_, usually);
  }
  const bool isMostlyStanding = usually - std::min(usual_, usualBefore_) >= kMostlyStanding;

  const auto since = now - std::max(changedAt_, resumedAt_);
  const bool measured = since >= std::max<microseconds>(roundTrip, kStandingFor);
  const bool isSudden = waiting_ >= kSudden && since >= roundTrip + kSuddenFor;
  const bool isLongStanding =
      now - slowedAt_ >= std::max<microseconds>(roundTrip, kLongStandingFor) &&
      (shortestTrip(now - kLongStandingFor) - base >= kStanding || isMostlyStanding);
  // When little is sent, the queue is someone else's, or the network froze.
  if (!isShared_ && isUsed(now) &&
      ((measured && standing >= kStanding) || isSudden || isLongStanding)) {
    if (notDrainingSince_ && now - *notDrainingSince_ >= kDrainWindow) {
      isShared_ = true;
      tryAt_ = now + kTryEvery;
      return;
    }
    limit_ = std::max(arrivingPerSecond(), rate_ * kMostAtOnce);
    if (waiting_ >= kLongWait) { // Something changed.
      lately_ = 0;
      latelyBefore_ = 0;
    }
    const double lately = std::max(lately_, latelyBefore_) * kOfLately;
    slowTo(std::max(std::min(rate_, limit_) * kAfterQueue, std::min(rate_, lately)), now);
    return;
  }

  if (const auto total = arrivedCount_ + lostCount_;
      total >= kEnoughToCountLosses && now - lossesSince_ >= kWindow) {
    lossesSince_ = now;
    const auto share = static_cast<double>(lostCount_) / static_cast<double>(total);
    arrivedCount_ = 0;
    lostCount_ = 0;
    const double unusual = share - 2 * usualLoss_;
    usualLoss_ = std::min(usualLoss_ + (share - usualLoss_) * kNewShare, kMostUsual);
    burst_ = unusual >= kSomeLost ? kLeastBurst : std::min(burst_ * kBurstStep, kMostBurst);
    if (unusual >= kManyLost) {
      limit_ = std::clamp(arrivingPerSecond(), rate_ * kMostAtOnce, rate_);
      slowTo(limit_ * kAfterQueue, now);
      return;
    }
    if (unusual >= kSomeLost) {
      limit_ = rate_;
      slowTo(limit_ * kAfterSomeLost, now);
      return;
    }
  }

  if (now - changedAt_ < kStep || rateBefore_ || !isUsed(now)) {
    return;
  }
  if (isShared_) {
    const bool isFull = now - heldBackAt_ <= kWindow && carried() < kCarried * rate_;
    if (beganWithLittle_ && (isFull || !keepsUp())) {
      // Not even the little arrives, so the network got slow, and the queue is ours.
      isShared_ = beganWithLittle_ = false;
      littleSince_.reset();
      rateAtQueue_.reset();
      return;
    }
    if (!isFull) {
      rate_ = std::min(rate_ * kStepBelow, kMost);
    } else if (now - slowedAt_ >= std::max<microseconds>(roundTrip, kDrainWindow)) {
      slowTo(std::max(carried() * kAfterFull, rate_ * kMostAtOnce), now);
    }
    changedAt_ = now;
    return;
  }
  if (standing >= kStanding) { // Of the last few packets alone, all may be late by chance.
    return;
  }
  const double place = limit_ == 0 ? 0 : rate_ / limit_;
  const double step = limit_ == 0         ? kStepUnknown
                      : place < kNearFrom ? kStepBelow
                      : place < kNearTo   ? kStepNear
                                          : kStepAbove;
  rate_ = std::min(rate_ * step, kMost);
  changedAt_ = now;
}

double Rate::mostOnTheWay() const {
  // What waits in a queue that is surely of someone else is on its way too.
  const auto shortest = shortestRoundTrip_ == microseconds::max() ? 0us : shortestRoundTrip_;
  const auto roundTrip = beganWithLittle_ ? roundTrip_ : shortest;
  return rate_ * std::chrono::duration<double>{roundTrip + kExtraOnTheWay}.count();
}

} // namespace net
