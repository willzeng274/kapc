#include "connected.hpp"

#include <input/native.hpp>
#include <session.hpp>
#include <session/session.hpp>

#include <atomic>

using session::Access;
using session::Session;

namespace {

class Nothing final : public input::Injector::Native {
public:
  void move(double, double, const std::set<input::Button>&) override {}
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(input::Button, bool, int) override {}
  void scroll(int, int, bool) override {}
  void key(int, input::Key, bool, bool) override {}
};

// Two whole computers without real devices.
struct Pair {
  Connected both;
  std::atomic<int> pictures{};
  int taking{};
  bool pointer{};
  int voices{};
  Session a{parts()};
  Session b{parts()};

  Session::Parts parts() {
    return {.wake = [] {},
            .onPicture = [this](const video::Picture&) { ++pictures; },
            .take =
                [this](const auto& wanted, const auto& onPicture) {
                  pointer = wanted.withPointer;
                  onPicture(video::fromPixels(std::vector<std::uint32_t>(320 * 180, 0xFF336699),
                                              {320, 180}));
                  ++taking;
                  return std::shared_ptr<session::ScreenHost::Pictures>{
                      new session::ScreenHost::Pictures, [this](auto* gone) {
                        --taking;
                        delete gone;
                      }};
                },
            .makeInjector = [] { return input::Injector{std::make_unique<Nothing>()}; },
            .look = [] { return std::nullopt; },
            .whereIsPointer = [] { return std::nullopt; },
            .devices = {.system = [](const auto&) { return std::make_shared<int>(); },
                        .microphone = [](const auto&) { return std::make_shared<int>(); },
                        .speaker = [](const auto&) { return std::make_shared<int>(); },
                        .voice =
                            [this](const auto&) {
                              ++voices;
                              return std::shared_ptr<void>{
                                  &voices, [](void* count) { --*static_cast<int*>(count); }};
                            }}};
  }

  Pair() {
    connect(both.a, a);
    connect(both.b, b);
    a.setScreens({{.id = 7, .name = "Main", .pixels = {320, 180}, .place = {320, 180}}},
                 both.a.link());
  }
  static void connect(Connected::Side& side, Session& session) {
    side.onMessage = [&](const net::MessageReceived& received) {
      session.on(received, side.link(), net::Clock::now());
    };
    side.onDatagram = [&](const net::Bytes& data) {
      session.on(net::DatagramReceived{data}, side.link(), net::Clock::now());
    };
    side.update = [&](const net::Time now) { return session.update(side.link(), now); };
  }
};

} // namespace

TEST_CASE("one computer uses another after it was allowed to") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.viewer().screens().empty(); }));
  CHECK(test.b.ours() == Access::allowed);

  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.pictures > 0; }));
  CHECK(test.pointer);
  test.b.controller().take(test.both.b.link());
  CHECK(test.both.runUntil([&] { return !test.pointer && test.a.isControlled(); }));

  // And it can end that at any time.
  test.a.answer(false, test.both.a.link());
  CHECK(test.both.runUntil([&] { return test.b.ours() == Access::refused; }));
  CHECK(test.taking == 0);
  CHECK(!test.a.isControlled());
}

TEST_CASE("a computer that stopped using another has to ask again") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.viewer().screens().empty(); }));
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  test.b.controller().take(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.pictures > 0 && test.a.isControlled(); }));

  test.b.stopUsing(test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.a.theirs() == Access::none; }));
  CHECK(test.taking == 0);
  CHECK(!test.a.isControlled());
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  test.b.controller().take(test.both.b.link());
  test.both.runFor(std::chrono::milliseconds{50});
  CHECK(test.taking == 0);
  CHECK(!test.a.isControlled());
}

TEST_CASE("nothing goes on while one of them pauses it") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.viewer().screens().empty(); }));
  const auto start = [&] {
    test.b.controller().take(test.both.b.link());
    session::ClipboardShare::send({{{"text/plain", {std::byte{'h'}}}}}, test.both.b.link());
  };
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  start();
  const auto goesOn = [&] { return test.taking == 1 && test.a.isControlled(); };
  REQUIRE(test.both.runUntil([&] { return goesOn() && test.pictures > 0; }));
  CHECK(test.a.copied());

  const auto isStill = [&] {
    start();
    test.both.runFor(std::chrono::milliseconds{50}); // Some were on their way.
    const int before = test.pictures;
    test.both.runFor(std::chrono::milliseconds{50});
    return test.taking == 0 && !test.a.isControlled() && !test.a.copied() &&
           test.pictures == before && !test.a.isSharing() && !test.b.isSharing();
  };
  test.a.pauseForThem(true, test.both.a.link());
  CHECK(!goesOn());
  REQUIRE(test.both.runUntil([&] { return test.b.paused().byThem; }));
  CHECK(isStill());
  test.b.pause(true, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.pausedForThem().byThem; }));
  // Both have to end it.
  test.a.pauseForThem(false, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.paused().byThem; }));
  CHECK(isStill());
  // What was asked for meanwhile starts then.
  test.b.pause(false, test.both.b.link());
  CHECK(test.both.runUntil(goesOn));
}

TEST_CASE("the computer that is used can end a part of it") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.viewer().screens().empty(); }));
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  test.b.controller().take(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.taking == 1 && test.a.isControlled(); }));

  test.a.keepInput(true, test.both.a.link());
  CHECK(!test.a.isControlled());
  CHECK(test.taking == 1);
  CHECK(test.both.runUntil([&] { return test.pointer; }));
  CHECK(test.both.runUntil([&] { return test.b.controller().allowed() == false; }));
  // The other one cannot take it again by itself.
  test.b.controller().take(test.both.b.link());
  CHECK(!test.both.runUntil([&] { return test.a.isControlled(); }));
  CHECK(!test.a.wantsInput()); // And nobody is asked, because the answer is known.
  test.a.keepInput(false, test.both.a.link());
  CHECK(test.both.runUntil(
      [&] { return test.a.isControlled() && test.b.controller().allowed() == true; }));
  test.a.stopShowing(test.both.a.link());
  CHECK(test.taking == 0);
  CHECK(test.both.runUntil([&] { return test.b.stoppedShowing(); }));
  // It may start again.
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  CHECK(test.both.runUntil([&] { return test.taking == 1; }));
}

TEST_CASE("nothing can be seen or used without being allowed to") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  test.b.viewer().watch({.screen = 7}, test.both.b.link());
  test.b.controller().take(test.both.b.link());
  test.b.sound().listen(true, test.both.b.link());
  test.both.runFor(std::chrono::milliseconds{50});
  CHECK(test.a.theirs() == Access::asked);
  CHECK(test.taking == 0);
  CHECK(!test.a.isControlled());
  CHECK(test.b.viewer().screens().empty());
}

TEST_CASE("nothing can be copied to or said on a computer without being allowed to") {
  Pair test;
  const auto comeThrough = [&] {
    session::ClipboardShare::send({{{"text/plain", {std::byte{'h'}}}}}, test.both.b.link());
    net::Bytes sound;
    REQUIRE(kapb::encode(
        session::Sound{
            .source = session::Source::microphone, .number = 1, .sound = {}, .before = {}},
        sound));
    test.both.b.link().sendDatagram(sound);
    test.both.runFor(std::chrono::milliseconds{50});
    return test.a.copied().has_value() || test.voices > 0;
  };
  CHECK(!comeThrough());
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  CHECK(!comeThrough());
  test.a.answer(true, test.both.a.link());
  CHECK(comeThrough());
  CHECK(test.voices == 1);
  test.a.answer(false, test.both.a.link());
  CHECK(test.voices == 0);
  CHECK(!comeThrough());
}

TEST_CASE("what is copied on one computer is there on the other") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return test.b.ours() == Access::allowed; }));
  const clipboard::Content content{{{"text/plain", {std::byte{'h'}, std::byte{'i'}}}}};
  session::ClipboardShare::send(content, test.both.a.link());
  std::optional<clipboard::Content> copied;
  CHECK(test.both.runUntil([&] {
    copied = test.b.copied();
    return copied.has_value();
  }));
  CHECK(copied == content);
}
