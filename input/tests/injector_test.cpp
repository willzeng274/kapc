#include <input/native.hpp>

#include <doctest/doctest.h>

#include <cstdlib>
#include <string>
#include <vector>

#if !defined(__APPLE__) && !defined(_WIN32)
#include <X11/Xlib.h>
#endif

using input::Button;
using input::Injector;
using input::Phase;

namespace {

using Log = std::vector<std::string>;

// Writes down what it is told to do.
class Paper final : public Injector::Native {
public:
  explicit Paper(Log& log) : log_{log} {}
  void move(double, double, const std::set<Button>& held) override {
    log_.push_back(held.empty() ? "move" : "drag");
  }
  void moveBy(const int right, const int down, const std::set<Button>&) override {
    log_.push_back("by " + std::to_string(right) + " " + std::to_string(down));
  }
  void button(const Button button, const bool down, const int clicks) override {
    log_.push_back("button " + std::to_string(static_cast<int>(button)) +
                   (down ? " down " : " up ") + std::to_string(clicks));
  }
  void scroll(int, int, bool) override { log_.push_back("scroll"); }
  void key(int, const input::Key key, const bool down, const bool repeats) override {
    log_.push_back(std::to_string(key & 0xFF) + (repeats ? " again" : down ? " down" : " up"));
  }
  void write(const std::string& text) override { log_.push_back("write " + text); }
  void swipe(const input::SwipeMove& move) override {
    log_.push_back("swipe " + std::to_string(static_cast<int>(move.phase)));
  }
  void pinch(const Phase phase, double) override {
    log_.push_back("pinch " + std::to_string(static_cast<int>(phase)));
  }

private:
  Log& log_;
};

constexpr input::Key kA = 0x70004;
constexpr input::Key kShift = 0x700E1;

} // namespace

TEST_CASE("nothing stays down after the injector is gone") {
  Log log;
  {
    Injector injector{std::make_unique<Paper>(log)};
    injector.key(kShift, true);
    injector.key(kA, true);
    injector.button(Button::left, true, 1);
    injector.pinch(Phase::begin, 0);
    injector.swipe({.phase = input::SwipeMove::Phase::begin, .isVertical = true});
    log.clear();
  }
  CHECK(log == Log{"4 up", "225 up", "button 1 up 1", "pinch 3", "swipe 3"});
}

TEST_CASE("presses and releases that change nothing are left out") {
  Log log;
  Injector injector{std::make_unique<Paper>(log)};
  injector.key(kA, false);
  injector.button(Button::right, false, 1);
  injector.pinch(Phase::change, 0.1);
  injector.swipe({.phase = input::SwipeMove::Phase::change, .way = 0.1});
  CHECK(log.empty());
  injector.key(kShift, true);
  injector.key(kShift, true);
  injector.button(Button::left, true, 2);
  injector.button(Button::left, true, 2);
  CHECK(log == Log{"225 down", "button 1 down 2"});
}

TEST_CASE("a key that stays down repeats") {
  Log log;
  Injector injector{std::make_unique<Paper>(log)};
  injector.key(kA, true);
  injector.key(kA, true);
  injector.key(kA, false);
  CHECK(log == Log{"4 down", "4 again", "4 up"});
}

TEST_CASE("the mouse drags while a button is down") {
  Log log;
  Injector injector{std::make_unique<Paper>(log)};
  injector.move(1, 1);
  injector.button(Button::left, true, 1);
  injector.move(2, 2);
  CHECK(log == Log{"move", "button 1 down 1", "drag"});
}

TEST_CASE("small movements add up") {
  Log log;
  Injector injector{std::make_unique<Paper>(log)};
  for (int time = 0; time < 5; ++time) {
    injector.moveBy(0.5, -0.375);
  }
  CHECK(log == Log{"by 1 0", "by 0 -1", "by 1 0"});
}

TEST_CASE("one types while another uses the mouse") {
  Log log;
  Injector::Seat seat;
  const auto join = [&] { return *seat.join([&] { return std::make_unique<Paper>(log); }); };
  auto one = join();
  auto other = join();
  one.move(1, 1);
  other.key(kA, true);
  one.button(Button::left, true, 1);
  other.key(kA, false);
  one.move(2, 2);
  one.button(Button::left, false, 1);
  CHECK(log == Log{"move", "4 down", "button 1 down 1", "4 up", "drag", "button 1 up 1"});
}

TEST_CASE("what two hold down stays down until both let go") {
  Log log;
  Injector::Seat seat;
  const auto join = [&] { return *seat.join([&] { return std::make_unique<Paper>(log); }); };
  auto one = join();
  one.key(kShift, true);
  {
    auto other = join();
    other.key(kShift, true);
    other.button(Button::right, true, 1);
    one.button(Button::right, true, 1);
  } // Its connection is lost.
  CHECK(log == Log{"225 down", "button 2 down 1"});
  one.key(kShift, false);
  one.button(Button::right, false, 1);
  CHECK(log == Log{"225 down", "button 2 down 1", "225 up", "button 2 up 1"});
}

TEST_CASE("two can write the same letter at the same time") {
  Log log;
  Injector::Seat seat;
  const auto join = [&] { return *seat.join([&] { return std::make_unique<Paper>(log); }); };
  auto one = join();
  auto other = join();
  one.key(kA, true);
  other.key(kA, true);
  one.key(kA, false);
  other.key(kA, false);
  CHECK(log == Log{"4 down", "4 down", "4 up"});
}

#if !defined(__APPLE__) && !defined(_WIN32)

// Only where it cannot get in anyone's way.
TEST_CASE("the desktop does what it is told" *
          doctest::skip(std::getenv("KAPC_TEST_INPUT") == nullptr)) {
  auto injector = Injector::make();
  REQUIRE(injector);
  const std::unique_ptr<Display, int (*)(Display*)> display{XOpenDisplay(nullptr), &XCloseDisplay};
  REQUIRE(display);
  struct Pointer {
    int x{};
    int y{};
    unsigned buttons{};
  };
  const auto pointer = [&] {
    Window window{};
    int ignored = 0;
    Pointer result;
    XQueryPointer(display.get(), DefaultRootWindow(display.get()), &window, &window, &result.x,
                  &result.y, &ignored, &ignored, &result.buttons);
    return result;
  };
  injector->move(123, 45);
  CHECK(pointer().x == 123);
  CHECK(pointer().y == 45);
  injector->button(Button::right, true, 1);
  CHECK((pointer().buttons & Button3Mask) != 0);
  injector->button(Button::right, false, 1);
  CHECK((pointer().buttons & Button3Mask) == 0);
  injector->key(kShift, true);
  CHECK((pointer().buttons & ShiftMask) != 0);
  injector->releaseAll();
  CHECK((pointer().buttons & ShiftMask) == 0);
}

#endif

TEST_CASE("text is written in order, with keys for lines and tabs") {
  Log log;
  Injector injector{std::make_unique<Paper>(log)};
  injector.write("one\ntwo\r\n\tthree \xF0\x9F\x8E\x89");
  CHECK(log == Log{"write one", "40 down", "40 up", "write two", "40 down", "40 up", "43 down",
                   "43 up", "write three \xF0\x9F\x8E\x89"});
}
