#include <session/voice_call.hpp>

#include "send.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

namespace session {
namespace {

using namespace std::chrono_literals;

// About as long as phones do.
constexpr auto kRingsFor = 40s;
// Longer than it takes to change to another Wi-Fi, or to start kapc again.
constexpr auto kComesBackIn = 30s;
// Often enough for who speaks.
constexpr auto kTellEvery = 50ms;
constexpr std::size_t kLongestName = 100; // A line.
constexpr std::size_t kMostPeople = 64;   // Nobody understands anyone long before.

// Bits.
constexpr std::uint8_t kMuted = 1;
constexpr std::uint8_t kSpeaks = 2;

void addNew(std::vector<Speaker>& to, const std::vector<Speaker>& from) {
  std::ranges::copy_if(from, std::back_inserter(to), [&](const auto& each) {
    return std::ranges::find(to, each.id, &Speaker::id) == to.end();
  });
}

} // namespace

std::uint64_t VoiceCall::idOf(const net::Key& key) {
  std::uint64_t id = 0;
  std::memcpy(&id, key.data(), sizeof(id));
  return id;
}

VoiceCall::VoiceCall(const net::Key& own, Parts parts)
    : own_{idOf(own)}, parts_{std::move(parts)} {}
VoiceCall::~VoiceCall() = default;

template <typename Message> void VoiceCall::send(const net::Key& to, const Message& message) {
  if (auto* const link = parts_.linkTo(to)) {
    session::send(message, net::Stream::control, *link);
  }
}

std::size_t VoiceCall::count(const Stage stage) const {
  return static_cast<std::size_t>(
      std::ranges::count_if(others_, [&](const auto& each) { return each.second.stage == stage; }));
}

bool VoiceCall::isHeard(const std::uint64_t id) const {
  return std::ranges::any_of(others_, [&](const auto& each) {
    return each.second.stage == Stage::joined &&
           std::ranges::find(each.second.heard, id, &Speaker::id) != each.second.heard.end();
  });
}

bool VoiceCall::isWith(const net::Key& key) const {
  return isIn_ && isHeard(idOf(key));
}

void VoiceCall::ring(const net::Key& key, const net::Time now) {
  const auto known = others_.find(key);
  if (known != others_.end() && known->second.stage == Stage::ringing) {
    return answer(key, true, now); // Both want the same.
  }
  if (known != others_.end() || isHeard(idOf(key)) || parts_.linkTo(key) == nullptr) {
    return;
  }
  others_[key] = {.stage = Stage::calling, .since = now};
  send(key, Ring{.on = true});
}

void VoiceCall::answer(const net::Key& key, const bool joins, const net::Time now) {
  const auto known = others_.find(key);
  if (known == others_.end() || known->second.stage != Stage::ringing) {
    return;
  }
  send(key, AnswerRing{.joins = joins});
  if (joins) {
    join(key, true, now);
  } else {
    remove(key);
  }
}

void VoiceCall::join(const net::Key& key, const bool isIn, const net::Time now) {
  if (!sound_) {
    sound_ = std::make_unique<sound::Call>(parts_.wake, parts_.devices);
    isMuted_ = true;
    journal::write("call_begins");
  }
  isIn_ = isIn_ || isIn;
  sound_->listen(isIn_);
  auto& other = others_[key];
  if (other.sound != 0) {
    sound_->remove(other.sound);
  }
  other = {.stage = Stage::joined, .since = now, .sound = ++lastSound_};
  sound_->add(other.sound);
  tellAt_ = {};
}

void VoiceCall::remove(const net::Key& key) {
  if (const auto known = others_.find(key); known != others_.end()) {
    if (sound_ && known->second.sound != 0) {
      sound_->remove(known->second.sound);
    }
    others_.erase(known);
  }
  tellAt_ = {};
}

void VoiceCall::endIfAlone() {
  const auto joined = count(Stage::joined) + count(Stage::lost);
  // Whoever only passes on is of no use for a single one.
  if (!sound_ || joined > (isIn_ ? 0U : 1U)) {
    return;
  }
  for (auto each = others_.begin(); each != others_.end();) {
    const auto [key, stage] = std::pair{each->first, each->second.stage};
    ++each;
    if (stage == Stage::joined || stage == Stage::lost) {
      send(key, LeaveCall{});
      remove(key);
    }
  }
  sound_.reset();
  isIn_ = false;
  isMuted_ = true;
  journal::write("call_ended");
}

void VoiceCall::leave() {
  for (auto each = others_.begin(); each != others_.end();) {
    const auto [key, stage] = std::pair{each->first, each->second.stage};
    ++each;
    if (stage == Stage::calling) {
      send(key, Ring{.on = false});
    }
    if (stage == Stage::calling || stage == Stage::lost) {
      remove(key);
    }
  }
  isIn_ = false;
  isMuted_ = true;
  if (sound_) {
    sound_->listen(false);
  }
  tellAt_ = {};
  endIfAlone();
}

void VoiceCall::setMuted(const bool on) {
  if (sound_ && isIn_) {
    isMuted_ = on;
    sound_->setMuted(on);
    tellAt_ = {};
  }
}

void VoiceCall::mute(const std::uint64_t id) {
  if (id == own_) {
    return setMuted(true);
  }
  for (const auto& [key, other] : others_) {
    if (other.stage == Stage::joined &&
        std::ranges::find(other.heard, id, &Speaker::id) != other.heard.end()) {
      return send(key, MuteThem{.id = id});
    }
  }
}

CallView VoiceCall::view() const {
  CallView result{.isIn = isIn_ && sound_ != nullptr, .isMuted = isMuted_, .speaks = speaks_};
  for (const auto& [key, other] : others_) {
    if (other.stage == Stage::calling) {
      result.calling.push_back(key);
    } else if (other.stage == Stage::ringing && !result.ringing) {
      result.ringing = key;
      for (const auto& each : other.heard) {
        if (each.id != idOf(key)) {
          result.alreadyIn.push_back(each.name);
        }
      }
    }
    if (result.isIn && other.stage == Stage::joined) {
      addNew(result.others, other.heard);
    }
  }
  std::erase_if(result.others, [&](const auto& each) { return each.id == own_; });
  return result;
}

std::vector<Speaker> VoiceCall::heardBy(const net::Key& key) const {
  std::vector<Speaker> result;
  if (isIn_ || others_.at(key).stage == Stage::calling) {
    result.push_back({.id = own_, .name = name_, .isMuted = isMuted_, .speaks = speaks_});
  }
  for (const auto& [other, state] : others_) {
    if (other != key && state.stage == Stage::joined) {
      addNew(result, state.heard);
    }
  }
  std::erase_if(result, [&](const auto& each) { return each.id == idOf(key); });
  result.resize(std::min(result.size(), kMostPeople));
  return result;
}

bool VoiceCall::on(const net::Key& from, const net::ByteView message, const net::Time now) {
  const auto known = others_.find(from);
  const auto stage = known == others_.end() ? std::nullopt : std::optional{known->second.stage};
  if (const auto ring = kapb::decode<Ring>(message)) {
    if (!ring->on) {
      if (stage == Stage::ringing) {
        remove(from);
        parts_.onNews(News::missed, from);
      }
    } else if (stage == Stage::calling || stage == Stage::lost) {
      send(from, AnswerRing{.joins = true}); // Both want the same.
      join(from, stage == Stage::calling, now);
    } else if (isHeard(idOf(from))) {
      send(from, AnswerRing{.joins = false}); // In a circle everyone would echo.
    } else if (stage != Stage::joined) {
      others_[from] = {.stage = Stage::ringing, .since = now};
    }
    return true;
  }
  if (const auto answer = kapb::decode<AnswerRing>(message)) {
    if (stage == Stage::calling || stage == Stage::lost) {
      if (answer->joins) {
        join(from, stage == Stage::calling, now);
      } else {
        remove(from);
        if (stage == Stage::calling) {
          parts_.onNews(News::declined, from);
        }
      }
    } else if (answer->joins && stage != Stage::joined) {
      send(from, LeaveCall{}); // It was too late.
    }
    return true;
  }
  if (const auto heard = kapb::decode<HeardInCall>(message)) {
    if (stage != Stage::joined && stage != Stage::ringing) {
      return true;
    }
    std::vector<Speaker> people;
    std::size_t at = 0;
    for (const auto each : heard->people) {
      const auto size = std::min<std::size_t>(each.name, heard->names.size() - at);
      people.push_back({.id = each.id,
                        .name = std::string{heard->names.substr(at, size)},
                        .isMuted = (each.flags & kMuted) != 0,
                        .speaks = (each.flags & kSpeaks) != 0});
      at += size;
    }
    known->second.heard = std::move(people);
    tellAt_ = {};
    return true;
  }
  if (const auto wanted = kapb::decode<MuteThem>(message)) {
    if (stage == Stage::joined) {
      if (wanted->id == own_ && !isMuted_) {
        parts_.onNews(News::mutedByOther, from);
      }
      mute(wanted->id);
    }
    return true;
  }
  if (kapb::decode<LeaveCall>(message)) {
    if (stage == Stage::joined || stage == Stage::lost) {
      remove(from);
      endIfAlone();
    }
    return true;
  }
  return false;
}

void VoiceCall::onDatagram(const net::Key& from, const net::ByteView data) {
  const auto known = others_.find(from);
  if (!sound_ || known == others_.end() || known->second.stage != Stage::joined) {
    return;
  }
  if (const auto sound = kapb::decode<Sound>(data); sound && sound->source == Source::call) {
    ++arrived_;
    sound_->give(known->second.sound, {.number = sound->number,
                                       .sound = {sound->sound.begin(), sound->sound.end()},
                                       .before = {sound->before.begin(), sound->before.end()}});
  }
}

void VoiceCall::onConnected(const net::Key& key, const net::Time) {
  if (const auto known = others_.find(key);
      known != others_.end() && known->second.stage == Stage::lost) {
    send(key, Ring{.on = true});
  }
}

void VoiceCall::onLost(const net::Key& key, const net::Time now) {
  const auto known = others_.find(key);
  if (known == others_.end()) {
    return;
  }
  if (known->second.stage != Stage::joined) {
    remove(key);
    return;
  }
  sound_->remove(known->second.sound);
  known->second = {.stage = Stage::lost, .since = now};
  tellAt_ = {};
}

// When several join each other at the same moment, sound could go around forever. One of them has
// to end one connection. They all know who is there, and the first of these does it.
net::Time VoiceCall::openCircle(const net::Time now) {
  // Long enough for the others to hear about it, also through a relay.
  constexpr auto kFirstAfter = 300ms;
  constexpr auto kEachAfter = 300ms;
  std::vector<Speaker> all{{.id = own_}};
  std::optional<net::Key> twice;
  for (const auto& [key, other] : others_) {
    if (other.stage != Stage::joined) {
      continue;
    }
    const bool isKnown = std::ranges::any_of(other.heard, [&](const auto& each) {
      return std::ranges::find(all, each.id, &Speaker::id) != all.end();
    });
    twice = isKnown ? key : twice;
    addNew(all, other.heard);
  }
  if (!twice) {
    circleSince_.reset();
    return net::Time::max();
  }
  circleSince_ = circleSince_.value_or(now);
  const auto before = std::ranges::count_if(all, [&](const auto& each) { return each.id < own_; });
  const auto at = *circleSince_ + kFirstAfter + before * kEachAfter;
  if (now >= at) {
    send(*twice, LeaveCall{});
    remove(*twice);
    circleSince_.reset();
  }
  return at;
}

// To find out later why someone was not heard.
void VoiceCall::note(const net::Time now) {
  constexpr auto kNoteEvery = 1s; // Enough to see later when it was bad.
  if (now < noteAt_ || !journal::isDetailed()) {
    return;
  }
  noteAt_ = now + kNoteEvery;
  journal::write("call", {{"others", view().others.size()},
                          {"muted", isMuted_},
                          {"speaks", speaks_},
                          {"microphone_percent", std::lround(sound_->loudest() * 100)},
                          {"packets_in", std::exchange(arrived_, 0)},
                          {"packets_out", std::exchange(left_, 0)}});
}

net::Time VoiceCall::update(const net::Time now) {
  auto next = net::Time::max();
  for (auto each = others_.begin(); each != others_.end();) {
    const auto [key, stage] = std::pair{each->first, each->second.stage};
    const auto end = each->second.since +
                     (stage == Stage::lost ? net::Clock::duration{kComesBackIn} : kRingsFor);
    ++each;
    if (stage == Stage::joined) {
      continue;
    }
    if (now < end) {
      next = std::min(next, end);
      continue;
    }
    if (stage == Stage::calling) {
      send(key, Ring{.on = false});
    }
    remove(key);
    if (stage != Stage::lost) {
      parts_.onNews(stage == Stage::calling ? News::noAnswer : News::missed, key);
    }
  }
  next = std::min(next, openCircle(now));
  endIfAlone();
  if (const bool rings = count(Stage::ringing) > 0; rings != (bell_ != nullptr)) {
    bell_ = rings ? sound::ring(parts_.devices.speaker) : nullptr;
  }
  if (sound_) {
    for (const auto& [id, packet] : sound_->take()) {
      const auto to = std::ranges::find_if(
          others_, [&](const auto& other) { return other.second.sound == id; });
      net::Bytes data;
      auto* const link = to == others_.end() ? nullptr : parts_.linkTo(to->first);
      if (link != nullptr && kapb::encode(Sound{.source = Source::call,
                                                .number = packet.number,
                                                .sound = packet.sound,
                                                .before = packet.before},
                                          data)) {
        link->sendDatagram(std::move(data));
        ++left_;
      }
    }
    speaks_ = isIn_ && !isMuted_ && sound_->isSpeaking();
    note(now);
  }
  if (now < tellAt_) {
    return std::min(next, tellAt_);
  }
  tellAt_ = now + kTellEvery;
  for (auto& [key, other] : others_) {
    // Whoever is asked sees who is there already.
    if (other.stage != Stage::joined && other.stage != Stage::calling) {
      continue;
    }
    auto people = heardBy(key);
    if (other.told == people) {
      continue;
    }
    std::vector<InCall> all;
    std::string names;
    for (const auto& each : people) {
      const auto name = each.name.substr(0, kLongestName);
      all.push_back({.id = each.id,
                     .flags = static_cast<std::uint8_t>((each.isMuted ? kMuted : 0) |
                                                        (each.speaks ? kSpeaks : 0)),
                     .name = static_cast<std::uint8_t>(name.size())});
      names += name;
    }
    send(key, HeardInCall{.people = all, .names = names});
    other.told = std::move(people);
  }
  return sound_ ? std::min(next, tellAt_) : next;
}

} // namespace session
