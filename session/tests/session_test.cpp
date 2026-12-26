#include "connected.hpp"

#include <native.hpp>
#include <session/session.hpp>

#include <atomic>

using session::Access;
using session::Session;

namespace {

class Nothing final : public input::Injector::Native {
public:
  void move(double, double, const std::set<input::Button>&) override {}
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
  Session a{parts()};
  Session b{parts()};

  Session::Parts parts() {
    return {.wake = [] {},
            .onPicture = [this](const video::Picture&) { ++pictures; },
            .take =
                [this](std::uint32_t, const bool withPointer, const auto& onPicture) {
                  pointer = withPointer;
                  onPicture(video::fromPixels(std::vector<std::uint32_t>(320 * 180, 0xFF336699),
                                              {320, 180}));
                  ++taking;
                  return std::shared_ptr<void>{&taking,
                                               [](void* count) { --*static_cast<int*>(count); }};
                },
            .makeInjector = [] { return input::Injector{std::make_unique<Nothing>()}; },
            .look = [] { return std::nullopt; },
            .devices = {.system = [](const auto&) { return std::make_shared<int>(); },
                        .microphone = [](const auto&) { return std::make_shared<int>(); },
                        .speaker = [](const auto&) { return std::make_shared<int>(); }}};
  }

  Pair() {
    connect(both.a, a);
    connect(both.b, b);
    a.setScreens({{.id = 7, .name = "Main", .pixels = {320, 180}, .place = {320, 180}}},
                 both.a.link());
    a.start("Desk", both.a.link());
    b.start("Laptop", both.b.link());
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
  CHECK(test.both.runUntil([&] { return test.b.name() == "Desk" && test.a.name() == "Laptop"; }));
  test.b.askToUse(test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return test.a.theirs() == Access::asked; }));
  test.a.answer(true, test.both.a.link());
  REQUIRE(test.both.runUntil([&] { return !test.b.viewer().screens().empty(); }));
  CHECK(test.b.ours() == Access::allowed);

  test.b.viewer().watch(7, test.both.b.link());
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

TEST_CASE("nothing can be seen or used without being allowed to") {
  Pair test;
  test.b.askToUse(test.both.b.link());
  test.b.viewer().watch(7, test.both.b.link());
  test.b.controller().take(test.both.b.link());
  test.b.sound().listen(true, test.both.b.link());
  test.b.say("hello", test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return !test.a.said().empty(); }));
  CHECK(test.a.said().front().text == "hello");
  CHECK(!test.a.said().front().byUs);
  CHECK(test.taking == 0);
  CHECK(!test.a.isControlled());
  CHECK(test.b.viewer().screens().empty());
}

TEST_CASE("what is copied on one computer is there on the other") {
  Pair test;
  const clipboard::Content content{{{"text/plain", {std::byte{'h'}, std::byte{'i'}}}}};
  session::ClipboardShare::send(content, test.both.a.link());
  std::optional<clipboard::Content> copied;
  CHECK(test.both.runUntil([&] {
    copied = test.b.copied();
    return copied.has_value();
  }));
  CHECK(copied == content);
}
