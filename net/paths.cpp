#include "paths.hpp"

#include <net/relay_wire.hpp>

#include <algorithm>
#include <utility>

namespace net {
namespace {

using namespace std::chrono_literals;

// Often enough that packets from both sides are on their way at the same time.
constexpr auto kFirstWait = 100ms;
// Routers forget a way that is quiet for 30 seconds (RFC 4787), so one that works is kept.
constexpr auto kKeepEvery = 20s;
constexpr auto kTryAgainEvery = 60s; // What does not work rarely starts to.
// Another connection sends at least this often while something happens.
constexpr auto kSilence = 1s;
// An answer takes a round trip, and Wi-Fi may stop for a moment. With this the way never changed on
// Wi-Fi that stops, and with half of it up to once in a minute.
constexpr auto kSlowest = 400ms;
// Two computers have fewer. Whoever says otherwise only makes this one send more.
constexpr std::size_t kMostPaths = 16;
constexpr std::size_t kMostAsked = 8;

// A relay is far away from both, slow, and paid for by someone. So anything else is better.
constexpr auto kCostOfRelay = std::chrono::microseconds{10s};
// Everything that leaves the home also takes from its connection to the internet.
constexpr auto kCostOfInternet = std::chrono::microseconds{10ms};
// Small differences are chance, and each change costs a moment.
constexpr auto kWorthIt = std::chrono::microseconds{5ms};
// Quiet Wi-Fi answers in 5 ms or in 200, by chance, so the quickest of several answers counts. With
// times measured on three computers, two equal ways changed up to 94 times an hour with one
// answer, 15 times with four, and twice with eight.
constexpr std::size_t kRecent = 8;

} // namespace

Paths::Paths(const Address& first, const bool chooses, const Time now)
    : current_{first}, chooses_{chooses} {
  auto& only = path(first, now);
  only.heardAt = now; // The handshake came from there.
  only.askAt = now + kKeepEvery;
}

Paths::Path& Paths::path(const Address& address, const Time now) {
  const auto found = std::ranges::find(paths_, address, &Path::address);
  if (found != paths_.end()) {
    return *found;
  }
  if (paths_.size() >= kMostPaths) { // The one that was silent for the longest time.
    const auto worst = std::ranges::min_element(paths_, {}, [&](const auto& each) {
      return each.address == current_ ? Time::max() : each.heardAt.value_or(Time::min());
    });
    paths_.erase(worst);
  }
  paths_.push_back({.address = address});
  hurry(paths_.back(), now);
  return paths_.back();
}

void Paths::hurry(Path& path, const Time now) {
  path.askAt = now;
  path.wait = kFirstWait;
}

void Paths::use(const Address& address, const Time now) {
  path(address, now);
  current_ = address;
  isLost_ = false;
}

void Paths::offer(const std::vector<Address>& addresses, const Time now) {
  isAsking_ = true;
  std::erase_if(paths_, [&](const auto& each) {
    return each.isOffered && each.address != current_ && !works(each, now) &&
           std::ranges::find(addresses, each.address) == addresses.end();
  });
  for (const auto& address : addresses) {
    auto& each = path(address, now);
    each.isOffered = true;
    if (!works(each, now)) {
      hurry(each, now);
    }
  }
}

void Paths::arrived(const Address& from, const Link::Arrival& arrival, const Time now) {
  isAsking_ = isAsking_ || arrival.question;
  const auto known = std::ranges::find(paths_, from, &Path::address);
  const bool isNew = known == paths_.end();
  auto& each = path(from, now);
  const auto before = std::exchange(each.heardAt, now);
  if (isNew || (arrival.question && !each.answeredAt)) {
    // Their packets get through, so ours may from now on.
    if (each.wait > kFirstWait || isNew) {
      hurry(each, now);
    }
  }
  if (arrival.answer) {
    if (const auto asked = each.asked.find(*arrival.answer); asked != each.asked.end()) {
      each.roundTrip = std::chrono::duration_cast<std::chrono::microseconds>(now - asked->second);
      each.recent.push_back(each.roundTrip);
      if (each.recent.size() > kRecent) {
        each.recent.pop_front();
      }
      each.answeredAt = now;
      each.asked.clear();
      each.askAt = now + kKeepEvery;
      each.wait = kFirstWait;
    }
  }
  if (from == current_) {
    isLost_ = false;
    wasBusy_ = !arrival.isProbe() && before && now - *before < kSilence;
  }
  if (!chooses_ && arrival.isNewest && !arrival.isProbe()) {
    current_ = from;
  }
  choose(now);
}

bool Paths::works(const Path& path, const Time now) const {
  return path.answeredAt && now - *path.answeredAt < 2 * kKeepEvery && path.asked.size() < 2;
}

std::chrono::microseconds Paths::costOf(const Path& path) {
  const auto quickest = path.recent.empty() ? 0us : std::ranges::min(path.recent);
  return quickest + (isAtRelay(path.address)   ? kCostOfRelay
                     : isPrivate(path.address) ? 0us
                                               : kCostOfInternet);
}

void Paths::choose(const Time now) {
  if (!chooses_) {
    return;
  }
  const auto own = std::ranges::find(paths_, current_, &Path::address);
  const Path* best = nullptr;
  for (const auto& each : paths_) {
    if (each.address != current_ && works(each, now) &&
        (best == nullptr || costOf(each) < costOf(*best))) {
      best = &each;
    }
  }
  if (best == nullptr) {
    return;
  }
  // Without a time of its own yet, only the kind counts.
  const bool isBetter =
      isAtRelay(current_) != isAtRelay(best->address)
          ? isAtRelay(current_)
          : own->answeredAt &&
                costOf(*best) + std::max(kWorthIt, std::ranges::min(own->recent) / 4) <
                    costOf(*own);
  if (isLost_ || isBetter) {
    current_ = best->address;
    isLost_ = false;
    wasBusy_ = false;
  }
}

Time Paths::update(const bool isWaiting, const Time now, const Ask& ask) {
  auto next = Time::max();
  if (!isAsking_) {
    return next;
  }
  const auto askNow = [&](Path& each) {
    const auto number = ++lastNumber_;
    each.asked.emplace(number, now);
    if (each.asked.size() > kMostAsked) {
      each.asked.erase(each.asked.begin());
    }
    each.askAt = now + each.wait;
    each.wait = std::min<Clock::duration>(each.wait * 2, kTryAgainEvery);
    ask(each.address, number);
  };

  const auto current = std::ranges::find(paths_, current_, &Path::address);
  // Whoever chooses has to notice when the current way ends.
  if (chooses_ && paths_.size() > 1 && (isWaiting || wasBusy_) && !isLost_) {
    const auto silentAt = *current->heardAt + kSilence;
    if (now < silentAt) {
      next = std::min(next, silentAt);
    } else if (current->asked.empty()) {
      current->wait = kFirstWait;
      askNow(*current);
    }
  }
  if (!current->asked.empty() && chooses_ && !isLost_) {
    const auto lostAt = current->asked.begin()->second + kSlowest + 2 * current->roundTrip;
    if (now >= lostAt) {
      isLost_ = true;
      // Everything that worked once may still do.
      for (auto& each : paths_) {
        hurry(each, now);
      }
    } else {
      next = std::min(next, lostAt);
    }
  }
  for (auto& each : paths_) {
    if (now >= each.askAt) {
      askNow(each);
    }
    next = std::min(next, each.askAt);
  }
  choose(now);
  return next;
}

} // namespace net
