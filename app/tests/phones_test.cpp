#include "phones.hpp"

#include <doctest/doctest.h>

#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

bool waitFor(const std::function<bool()>& isSo) {
  for (const auto end = net::Clock::now() + 20s; net::Clock::now() < end;) {
    if (isSo()) {
      return true;
    }
    std::this_thread::sleep_for(5ms);
  }
  return false;
}

// A program on this computer, with a real network.
struct Program {
  std::mutex mutex;
  app::View view;
  app::NodeThread thread;

  Program(const app::Settings& settings, const std::uint16_t port, const std::uint16_t other)
      : thread{port,
               settings,
               {},
               {.onView =
                    [this](app::View now) {
                      const std::scoped_lock lock{mutex};
                      view = std::move(now);
                    },
                .onPicture = [](const auto&, const auto&) {},
                .onCopied = [](const auto&) {},
                .onSettings = [](const auto&) {},
                .onTalk = [](const auto&, const auto&) {},
                .onNotice = [](const auto&) {},
                .portOfOthers = other}} {}

  app::View now() {
    const std::scoped_lock lock{mutex};
    return view;
  }
  std::optional<app::Computer> find(const std::string& name) {
    const auto all = now().computers;
    const auto found = std::ranges::find(all, name, &app::Computer::name);
    return found == all.end() ? std::nullopt : std::optional{*found};
  }
  bool reaches(const std::string& name) {
    const auto found = find(name);
    return found && found->stage == app::Stage::connected;
  }
};

app::Settings named(const std::string& name) {
  return {.secret = net::makeKeyPair().secret,
          .name = name,
          .phones = true,
          .relay = "http://127.0.0.1:9", // None, so that this only needs this computer.
          .known = {}};
}

} // namespace

TEST_CASE(
    "a phone is a device of its own for whoever may use the computer that it is connected to") {
  const auto before = fs::current_path();
  const auto folder = fs::temp_directory_path() / ("phones" + std::to_string(getpid()));
  fs::create_directories(folder);
  fs::current_path(folder);
  {
    const auto port = static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
    const auto other = static_cast<std::uint16_t>(port + 1);
    auto desk = named("Desk");
    auto laptop = named("Laptop");
    const auto keyOf = [](const auto& each) { return net::keyPairFrom(each.secret).open; };
    desk.known = {{.key = keyOf(laptop), .name = "Laptop", .withoutAsking = true}};
    laptop.known = {{.key = keyOf(desk), .name = "Desk", .addresses = {"127.0.0.1"}}};
    Program atDesk{desk, port, other};
    Program atLaptop{laptop, other, port};
    app::Phones phones{atDesk.thread,
                       std::make_shared<attached::Devices>(std::vector<fs::path>{FAKE_PHONE}),
                       folder / "phones", other};
    const auto look = [&] {
      phones.set(atDesk.now());
      phones.look();
    };
    REQUIRE(waitFor([&] {
      look();
      return atLaptop.reaches("A phone") && atDesk.reaches("A phone");
    }));
    const auto phone = *atLaptop.find("A phone");
    CHECK(atLaptop.now().computers.size() == 2);
    REQUIRE(waitFor([&] {
      look();
      const auto about = atLaptop.find("A phone")->about;
      return about && about->status.system == "iOS 27";
    }));

    atLaptop.thread.tell([&](app::Node& node) { node.use(phone.key); });
    REQUIRE(waitFor([&] { return atLaptop.find("A phone")->mayControl == true; }));
    atLaptop.thread.tell([&](app::Node& node) {
      node.control(phone.key, [](session::Controller& hands, net::Link& link) {
        hands.move({.screen = 1, .x = 0.5, .y = 0.25}, link);
        hands.button(input::Button::left, true, 1, link);
      });
    });
    CHECK(waitFor([&] {
      std::ifstream file{folder / "log"};
      const std::string log{std::istreambuf_iterator<char>{file}, {}};
      return log.find("move 0.500000 0.250000\npress down\n") != std::string::npos;
    }));

    // The app on a phone can lead here to the phone itself, without a question.
    const auto way = static_cast<std::uint16_t>(port + 2);
    atLaptop.thread.tell([&](app::Node& node) {
      node.openPort(keyOf(desk), way, {.target = 1, .what = session::kWayToPhone, .idle = 1h});
    });
    CHECK(waitFor([&] {
      look();
      std::ifstream file{folder / "log"};
      const std::string log{std::istreambuf_iterator<char>{file}, {}};
      return log.find("places 127.0.0.1:" + std::to_string(way) + "\n") != std::string::npos;
    }));
    CHECK_FALSE(atDesk.find("Laptop")->wantsPort);
    CHECK(atDesk.find("Laptop")->openPorts.empty());
    CHECK(waitFor([&] { return atDesk.find("Laptop")->kind == app::Kind::remote; }));
    atLaptop.thread.tell([&](app::Node& node) {
      node.openPort(keyOf(desk), way + 1, {.target = 1, .what = "a website", .idle = 1h});
    });
    CHECK(waitFor([&] { return atDesk.find("Laptop")->wantsPort.has_value(); }));

    // Another computer that reaches the same phone leaves it to the one that has it.
    app::Phones others{atLaptop.thread,
                       std::make_shared<attached::Devices>(std::vector<fs::path>{FAKE_PHONE}),
                       folder / "others", port};
    for (const auto end = net::Clock::now() + 2s; net::Clock::now() < end;) {
      look();
      others.set(atLaptop.now());
      others.look();
      std::this_thread::sleep_for(20ms);
    }
    CHECK(atLaptop.now().computers.size() == 2);
    CHECK_FALSE(fs::exists(folder / "others" / "one" / "settings"));

    // Nobody keeps what was taken from them.
    atDesk.thread.tell([&](app::Node& node) { node.forget(keyOf(laptop)); });
    CHECK(waitFor([&] {
      look();
      return !atLaptop.find("A phone") && !atLaptop.find("Desk");
    }));
  }
  fs::current_path(before);
  fs::remove_all(folder);
}
