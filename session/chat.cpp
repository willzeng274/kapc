#include <session/chat.hpp>

#include "send.hpp"

#include <algorithm>
#include <chrono>

namespace session {
namespace {

void sendSaid(const Said& said, net::Link& link) {
  send(Say{.id = said.id, .text = said.text}, net::Stream::control, link);
}

std::uint64_t microsecondsNow() {
  const auto time = std::chrono::system_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(time).count());
}

} // namespace

void Chat::say(std::string text, net::Link* const link) {
  // The clock may have been set back.
  talk_.lastOurs = std::max(microsecondsNow(), talk_.lastOurs + 1);
  talk_.said.push_back({.id = talk_.lastOurs, .byUs = true, .text = std::move(text)});
  if (link != nullptr) {
    sendSaid(talk_.said.back(), *link);
  }
}

void Chat::start(net::Link& link) {
  for (const auto& said : talk_.said) {
    if (!said.arrived) {
      sendSaid(said, link);
    }
  }
}

bool Chat::on(const net::ByteView message, net::Link& link) {
  if (const auto say = kapb::decode<Say>(message)) {
    // It comes again if they did not hear that it arrived.
    if (say->id > talk_.lastTheirs) {
      talk_.lastTheirs = say->id;
      talk_.said.push_back(
          {.id = say->id, .byUs = false, .arrived = true, .text = std::string{say->text}});
    }
    send(Heard{.id = say->id}, net::Stream::control, link);
    return true;
  }
  if (const auto heard = kapb::decode<Heard>(message)) {
    for (auto& said : talk_.said) {
      said.arrived |= said.byUs && said.id <= heard->id;
    }
    return true;
  }
  return false;
}

} // namespace session
