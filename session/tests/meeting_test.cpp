#include "connected.hpp"

#include <session/meeting.hpp>

using session::Meeting;
using Stage = session::Meeting::Stage;

namespace {

// Side a called side b.
struct Meetings {
  Connected both;
  Meeting a;
  Meeting b;

  Meetings(const bool aKnowsB, const bool bKnowsA, const net::Hash& atA = {},
           const net::Hash& atB = {}, const Meeting::Call call = Meeting::Call::fromUsToPair)
      : a{call, aKnowsB, atA}, b{Meeting::Call::fromThem, bKnowsA, atB} {
    connect(both.a, a);
    connect(both.b, b);
    a.start("Laptop", both.a.link());
    b.start("Desk", both.b.link());
  }
  static void connect(Connected::Side& side, Meeting& meeting) {
    side.onMessage = [&](const net::MessageReceived& received) {
      meeting.on(received.message, side.link());
    };
  }
  bool reach(const Stage atA, const Stage atB) {
    return both.runUntil([&] { return a.stage() == atA && b.stage() == atB; });
  }
};

} // namespace

TEST_CASE("computers that know each other go on at once") {
  Meetings test{true, true};
  CHECK(test.reach(Stage::done, Stage::done));
  CHECK(test.a.name() == "Desk");
  CHECK(test.b.name() == "Laptop");
}

TEST_CASE("both people have to agree when one computer is new") {
  Meetings test{true, false};
  REQUIRE(test.reach(Stage::typeCode, Stage::showCode));
  CHECK(test.a.code() == test.b.code());
  CHECK(test.a.code().size() == 6);
  SUBCASE("the one that types first") {
    test.a.enter(test.b.code(), test.both.a.link());
    CHECK(test.a.stage() == Stage::waiting);
    test.b.approve(test.both.b.link());
  }
  SUBCASE("the one that approves first") {
    test.b.approve(test.both.b.link());
    CHECK(test.b.stage() == Stage::waiting);
    test.a.enter(test.b.code(), test.both.a.link());
  }
  CHECK(test.reach(Stage::done, Stage::done));
}

TEST_CASE("both forget the other when one did and nobody wants to pair them") {
  for (const bool callerKnows : {true, false}) {
    CAPTURE(callerKnows);
    Meetings test{callerKnows, !callerKnows, {}, {}, Meeting::Call::fromUs};
    CHECK(test.reach(Stage::forgotten, Stage::forgotten));
  }
}

TEST_CASE("a wrong code ends it") {
  Meetings test{false, false};
  REQUIRE(test.reach(Stage::typeCode, Stage::showCode));
  test.b.approve(test.both.b.link());
  test.a.enter("12345", test.both.a.link());
  CHECK(test.a.stage() == Stage::failed);
  test.a.enter(test.b.code(), test.both.a.link());
  CHECK(test.a.stage() == Stage::failed);
  CHECK(test.b.stage() == Stage::waiting);
}

TEST_CASE("the codes differ when someone is in between") {
  Meetings test{false, false, net::Hash{std::byte{1}}, net::Hash{std::byte{2}}};
  REQUIRE(test.reach(Stage::typeCode, Stage::showCode));
  CHECK(test.a.code() != test.b.code());
}
