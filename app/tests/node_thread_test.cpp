#include "node_thread.hpp"

#include <input/native.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <random>

using namespace std::chrono_literals;

namespace {

class Nothing final : public input::Injector::Native {
public:
  void move(double, double, const std::set<input::Button>&) override {}
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(input::Button, bool, int) override {}
  void scroll(int, int, bool) override {}
  void key(int, input::Key, bool, bool) override {}
};

session::Session::Parts withoutDevices() {
  const auto silence = [](const auto&) { return std::make_shared<int>(); };
  return {
      .wake = {},
      .onPicture = {},
      .take =
          [](const auto&, const auto& onPicture) {
            onPicture(
                video::fromPixels(std::vector<std::uint32_t>(320 * 180, 0xFF336699), {320, 180}));
            return std::make_shared<session::ScreenHost::Pictures>();
          },
      .makeInjector = [] { return input::Injector{std::make_unique<Nothing>()}; },
      .look = [] { return std::nullopt; },
      .whereIsPointer = [] { return std::nullopt; },
      .devices = {.system = silence, .microphone = silence, .speaker = silence, .voice = silence}};
}

// One of two programs on this computer, with real sockets, threads and video.
struct Program {
  std::mutex mutex;
  app::View view;
  std::atomic<int> pictures{};
  app::NodeThread thread;

  Program(const std::uint16_t port, const std::uint16_t other)
      : thread{port,
               {.secret = net::makeKeyPair().secret, .name = "Program", .known = {}},
               {},
               {.onView =
                    [this](app::View now) {
                      const std::scoped_lock lock{mutex};
                      view = std::move(now);
                    },
                .onPicture = [this](const net::Key&, const video::Picture&) { ++pictures; },
                .onCopied = [](const auto&) {},
                .onSettings = [](const auto&) {},
                .onTalk = [](const auto&, const auto&) {},
                .onNotice = [](const auto&) {},
                .portOfOthers = other,
                .session = withoutDevices}} {}

  // The other program, once it is as far as that.
  app::Computer waitFor(const std::function<bool(const app::Computer&)>& isSo) {
    for (const auto end = net::Clock::now() + 15s; net::Clock::now() < end;) {
      {
        const std::scoped_lock lock{mutex};
        const auto found = std::ranges::find_if(view.computers, isSo);
        if (found != view.computers.end()) {
          return *found;
        }
      }
      std::this_thread::sleep_for(5ms);
    }
    FAIL("it did not happen");
    return {};
  }
};

} // namespace

TEST_CASE("a node works on its own thread, with a real network and real video") {
  // Different each time, so that two of these can run at once.
  const auto port = static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
  Program desk{port, static_cast<std::uint16_t>(port + 1)};
  Program laptop{static_cast<std::uint16_t>(port + 1), port};
  CHECK_THROWS(Program{port, port});

  desk.thread.tell([](app::Node& node) {
    node.setScreens({{.id = 7, .name = "Main", .pixels = {320, 180}, .place = {320, 180}}});
  });
  laptop.thread.tell([](app::Node& node) { node.pair("127.0.0.1"); });
  const auto atDesk = desk.waitFor([](auto& each) { return each.stage == app::Stage::showCode; });
  const auto atLaptop =
      laptop.waitFor([](auto& each) { return each.stage == app::Stage::typeCode; });
  laptop.thread.tell([&](app::Node& node) { node.enter(atLaptop.key, atDesk.code); });
  desk.thread.tell([&](app::Node& node) { node.approve(atDesk.key); });
  laptop.thread.tell([&](app::Node& node) { node.use(atLaptop.key); });
  desk.waitFor([](auto& each) { return each.theirs == session::Access::asked; });
  desk.thread.tell([&](app::Node& node) { node.answer(atDesk.key, true); });
  desk.waitFor([](auto& each) { return each.controlsUs; });
  for (const auto end = net::Clock::now() + 15s; laptop.pictures == 0 && net::Clock::now() < end;) {
    std::this_thread::sleep_for(5ms);
  }
  CHECK(laptop.pictures > 0);
}
