#include "connected.hpp"

#include <input/native.hpp>
#include <session/control_host.hpp>
#include <session/controller.hpp>

#include <cmath>
#include <string>
#include <vector>

using input::Button;
using input::Injector;
using namespace std::chrono_literals;

namespace {

using Log = std::vector<std::string>;

// Writes down what it is told to do.
class Paper final : public Injector::Native {
public:
  Paper(Log& log, const bool& allowed) : log_{log}, allowed_{allowed} {}
  void move(const double x, const double y, const std::set<Button>&) override {
    log_.push_back("move " + std::to_string(std::lround(x)) + " " + std::to_string(std::lround(y)));
  }
  void moveBy(const int right, const int down, const std::set<Button>&) override {
    log_.push_back("by " + std::to_string(right) + " " + std::to_string(down));
  }
  void button(const Button button, const bool down, const int clicks) override {
    log_.push_back("button " + std::to_string(static_cast<int>(button)) +
                   (down ? " down " : " up ") + std::to_string(clicks));
  }
  void scroll(const int right, const int down, const bool smooth) override {
    log_.push_back("scroll " + std::to_string(right) + " " + std::to_string(down) +
                   (smooth ? " smooth" : ""));
  }
  void key(int, const input::Key key, const bool down, bool) override {
    log_.push_back("key " + std::to_string(key & 0xFF) + (down ? " down" : " up"));
  }
  void setLocks(const input::Locks& locks) override {
    log_.push_back(std::string{"locks"} + (locks.caps ? " caps" : "") + (locks.num ? " num" : ""));
  }
  void swipe(const input::SwipeMove& move) override {
    log_.push_back("swipe " + std::to_string(static_cast<int>(move.phase)) + " " +
                   std::to_string(std::lround(move.way * 100)) + " " +
                   std::to_string(std::lround(move.speed * 100)));
  }
  void pinch(input::Phase, const double larger) override {
    log_.push_back("pinch " + std::to_string(std::lround(larger * 100)));
  }

  [[nodiscard]] bool isAllowed() const override { return allowed_; }

private:
  Log& log_;
  const bool& allowed_;
};

// Side b uses the mouse and keyboard of side a.
struct Controlling {
  Connected both;
  Log log;
  bool allowed{true};
  session::ControlHost host{[this]() -> std::optional<Injector> {
    return allowed ? std::optional{Injector{std::make_unique<Paper>(log, allowed)}} : std::nullopt;
  }};
  session::Controller controller;

  Controlling() {
    both.a.onMessage = [this](const net::MessageReceived& received) {
      host.on(received.message, both.a.link(), net::Clock::now());
    };
    both.a.update = [this](const net::Time now) { return host.update(both.a.link(), now); };
    both.b.onMessage = [this](const net::MessageReceived& received) {
      controller.on(received.message, both.b.link());
    };
    both.b.update = [this](net::Time) {
      controller.update(both.b.link());
      return net::Time::max();
    };
    host.setScreens(
        {{.id = 7, .name = "", .pixels = {}, .place = {1000, 500}},
         {.id = 9, .name = "", .pixels = {}, .left = -800, .top = 20, .place = {800, 600}}});
  }
};

} // namespace

TEST_CASE("the mouse and keyboard work in the right order and place") {
  Controlling test;
  auto& link = test.both.b.link();
  auto& controller = test.controller;
  controller.take(link);
  REQUIRE(test.both.runUntil([&] { return controller.allowed().has_value(); }));
  CHECK(*controller.allowed());

  controller.move({.screen = 9, .x = 0.5, .y = 0.5}, link);
  controller.button(Button::left, true, 2, link);
  controller.button(Button::left, false, 2, link);
  controller.setLocks({.caps = true}, link);
  controller.key(0x70004, true, link);
  controller.key(0x70004, false, link);
  controller.scroll(-3, 240, true, link);
  controller.pinch(input::Phase::begin, 0, link);
  controller.pinch(input::Phase::end, 0.25, link);
  controller.swipe({.phase = input::SwipeMove::Phase::begin, .isVertical = true}, link);
  controller.swipe({input::SwipeMove::Phase::end, true, 0.5, -2}, link);
  CHECK(test.both.runUntil([&] { return test.log.size() == 11; }));
  CHECK(test.log == Log{"move -400 320", "button 1 down 2", "button 1 up 2", "locks caps",
                        "key 4 down", "key 4 up", "scroll -3 240 smooth", "pinch 0", "pinch 25",
                        "swipe 1 0 0", "swipe 3 50 -200"});
}

TEST_CASE("a click takes its time, although all of it comes at once") {
  Controlling test;
  auto& link = test.both.b.link();
  auto& controller = test.controller;
  controller.take(link);
  REQUIRE(test.both.runUntil([&] { return controller.allowed().has_value(); }));
  const auto after = [&](const std::size_t lines) {
    const auto start = net::Clock::now();
    REQUIRE(test.both.runUntil([&] { return test.log.size() >= lines; }));
    return net::Clock::now() - start;
  };
  controller.move({.screen = 7, .x = 0.5, .y = 0.5}, link);
  controller.button(Button::left, true, 1, link);
  controller.button(Button::left, false, 1, link);
  controller.key(0x70004, true, link);
  after(1);
  CHECK(test.log.size() == 1);
  CHECK(after(2) > 20ms);
  CHECK(after(4) > 20ms);
  CHECK(test.log == Log{"move 500 250", "button 1 down 1", "button 1 up 1", "key 4 down"});

  // Whoever is there already does not wait.
  test.both.runFor(50ms);
  controller.move({.screen = 7, .x = 0.503, .y = 0.5}, link);
  controller.button(Button::left, true, 1, link);
  CHECK(after(6) < 20ms);

  // Nothing of it happens after someone stopped it.
  controller.move({.screen = 7, .x = 0.1, .y = 0.5}, link);
  controller.button(Button::left, false, 1, link);
  after(7);
  test.host.stop();
  const auto lines = test.log.size();
  test.both.runFor(60ms);
  CHECK(test.log.size() == lines);
}

TEST_CASE("the mouse never leaves the screen") {
  Controlling test;
  test.controller.take(test.both.b.link());
  test.controller.move({.screen = 7, .x = 5, .y = -5}, test.both.b.link());
  REQUIRE(test.both.runUntil([&] { return !test.log.empty(); }));
  CHECK(test.log == Log{"move 1000 0"});
}

TEST_CASE("only the newest place is sent when moves come faster than packets") {
  Controlling test;
  test.controller.take(test.both.b.link());
  for (int step = 0; step <= 500; ++step) {
    test.controller.move({.screen = 7, .x = step / 1000.0, .y = 0}, test.both.b.link());
  }
  CHECK(test.both.runUntil([&] { return !test.log.empty() && test.log.back() == "move 500 0"; }));
  CHECK(test.log.size() < 10);
}

TEST_CASE("all of a movement arrives when games want to know how far") {
  Controlling test;
  auto& link = test.both.b.link();
  test.controller.take(link);
  test.controller.move({.screen = 7, .x = 0.5, .y = 0.5}, link);
  for (int step = 0; step < 500; ++step) {
    test.controller.moveBy(3, -1.5, link);
  }
  test.controller.button(Button::left, true, 1, link);
  REQUIRE(test.both.runUntil(
      [&] { return !test.log.empty() && test.log.back() == "button 1 down 1"; }));
  int right = 0;
  int down = 0;
  for (const auto& line : test.log) {
    if (line.starts_with("by ")) {
      right += std::stoi(line.substr(3));
      down += std::stoi(line.substr(line.rfind(' ')));
    }
  }
  CHECK(right == 1500);
  CHECK(down == -750);
  CHECK(test.log.size() < 100); // Together, while the network is busy.
}

TEST_CASE("what is down goes up when control ends") {
  Controlling test;
  auto& link = test.both.b.link();
  test.controller.take(link);
  test.controller.key(0x700E3, true, link);
  test.controller.stop(link);
  test.controller.key(0x70004, true, link);
  REQUIRE(test.both.runUntil([&] { return test.log.size() == 2; }));
  // Something to wait for that comes after all of it.
  test.allowed = false;
  test.controller.take(link);
  CHECK(test.both.runUntil([&] { return test.controller.allowed() == false; }));
  CHECK(test.log == Log{"key 227 down", "key 227 up"});
}

TEST_CASE("control ends when the permission is taken back, and goes on when it is given again") {
  Controlling test;
  auto& link = test.both.b.link();
  test.controller.take(link);
  test.controller.key(0x700E3, true, link);
  REQUIRE(test.both.runUntil([&] { return test.log.size() == 1; }));
  test.allowed = false;
  CHECK(test.both.runUntil([&] { return test.controller.allowed() == false; }));
  CHECK(test.log == Log{"key 227 down", "key 227 up"});
  test.allowed = true;
  CHECK(test.both.runUntil([&] { return test.controller.allowed() == true; }));
  test.controller.key(0x70004, true, link);
  CHECK(test.both.runUntil([&] { return test.log.size() == 3; }));
}

TEST_CASE("a phone gets the mouse and the keys while it is looked at, and this computer none") {
  Connected both;
  Log here;
  Log there;
  const bool allowed = true;
  session::ControlHost host{
      [&] { return std::optional{Injector{std::make_unique<Paper>(here, allowed)}}; },
      [&](const auto screen) {
        CHECK(screen == 9);
        return std::optional{Injector{std::make_unique<Paper>(there, allowed)}};
      }};
  host.setScreens(
      {{.id = 7, .name = "", .pixels = {}, .place = {1000, 500}},
       {.id = 9, .name = "", .pixels = {}, .left = 100'000, .place = {100, 200}, .isApart = true}});
  session::Controller controller;
  both.a.onMessage = [&](const net::MessageReceived& received) {
    host.on(received.message, both.a.link(), net::Clock::now());
  };
  both.a.update = [&](const net::Time now) { return host.update(both.a.link(), now); };
  both.b.onMessage = [&](const net::MessageReceived& received) {
    controller.on(received.message, both.b.link());
  };
  auto& link = both.b.link();
  controller.take(link);
  controller.key(input::kFirstKey, true, link);
  REQUIRE(both.runUntil([&] { return !here.empty(); }));
  const auto before = here.size();

  host.watch(9); // Lets go of the key here first.
  CHECK(here.size() == before + 1);
  controller.key(input::kFirstKey, false, link);
  controller.move({.screen = 9, .x = 0.5, .y = 0.5}, link);
  controller.key(input::kFirstKey + 1, true, link);
  REQUIRE(both.runUntil([&] { return there.size() >= 2; }));
  CHECK(here.size() == before + 1);

  controller.move({.screen = 7, .x = 0.5, .y = 0.5}, link);
  REQUIRE(both.runUntil([&] { return here.size() > before + 1; }));
}
