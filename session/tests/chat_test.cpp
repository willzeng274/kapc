#include "connected.hpp"

#include <session/chat.hpp>

#include <algorithm>

using session::Chat;
using session::Talk;

namespace {

void connect(Connected::Side& side, Chat& chat) {
  side.onMessage = [&](const net::MessageReceived& received) {
    CHECK(chat.on(received.message, side.link()));
  };
}

std::string all(const Chat& chat) {
  std::string result;
  for (const auto& said : chat.talk().said) {
    result += (said.byUs ? "we: " : "they: ") + said.text + "\n";
  }
  return result;
}

bool allArrived(const Chat& chat) {
  return std::ranges::all_of(chat.talk().said, &session::Said::arrived);
}

} // namespace

TEST_CASE("what is said arrives in both directions") {
  Connected both;
  Chat a;
  Chat b;
  connect(both.a, a);
  connect(both.b, b);
  a.say("one", &both.a.link());
  a.say("two", &both.a.link());
  CHECK(!allArrived(a));
  CHECK(both.runUntil([&] { return allArrived(a); }));
  b.say("three", &both.b.link());
  CHECK(both.runUntil([&] { return allArrived(b); }));
  CHECK(all(a) == "we: one\nwe: two\nthey: three\n");
  CHECK(all(b) == "they: one\nthey: two\nwe: three\n");
}

TEST_CASE("a lost connection neither loses nor repeats anything") {
  Chat a;
  Chat b;
  a.say("before there was one", nullptr);
  SUBCASE("lost before it arrived") {
    const Connected lost;
  }
  SUBCASE("lost after it arrived, before the answer did") {
    Connected both;
    connect(both.b, b);
    both.a.onMessage = [](const auto&) {};
    a.start(both.a.link());
    CHECK(both.runUntil([&] { return !b.talk().said.empty(); }));
    CHECK(!allArrived(a));
  }
  SUBCASE("and the other computer cleared it") {
    Connected both;
    connect(both.b, b);
    both.a.onMessage = [](const auto&) {};
    a.start(both.a.link());
    CHECK(both.runUntil([&] { return !b.talk().said.empty(); }));
    b.clear();
    Connected again;
    connect(again.a, a);
    connect(again.b, b);
    a.start(again.a.link());
    CHECK(again.runUntil([&] { return allArrived(a); }));
    CHECK(b.talk().said.empty());
    return;
  }
  // Both start again with what they stored.
  Chat nextA{a.talk()};
  Chat nextB{b.talk()};
  Connected both;
  connect(both.a, nextA);
  connect(both.b, nextB);
  nextA.start(both.a.link());
  nextA.say("after", &both.a.link());
  CHECK(both.runUntil([&] { return allArrived(nextA); }));
  CHECK(all(nextB) == "they: before there was one\nthey: after\n");
}
