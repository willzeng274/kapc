#include "node.hpp"

#include <native.hpp>

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <random>

using namespace std::chrono_literals;
using app::Computer;
using app::Node;
using app::Settings;
using app::Stage;
using session::Access;

namespace {

// Different each time, so that two of these can run at once.
const auto kDesk = static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
const auto kLaptop = static_cast<std::uint16_t>(kDesk + 1);

class Nothing final : public input::Injector::Native {
public:
  void move(double, double, const std::set<input::Button>&) override {}
  void button(input::Button, bool, int) override {}
  void scroll(int, int, bool) override {}
  void key(int, input::Key, bool, bool) override {}
};

session::Session::Parts fakeParts() {
  return {.wake = {},
          .onPicture = {},
          .take =
              [](std::uint32_t, bool, const auto& onPicture) {
                onPicture(video::fromPixels(std::vector<std::uint32_t>(320 * 180, 0xFF336699),
                                            {320, 180}));
                return std::make_shared<int>();
              },
          .makeInjector = [] { return input::Injector{std::make_unique<Nothing>()}; },
          .look = [] { return std::nullopt; },
          .devices = {.system = [](const auto&) { return std::make_shared<int>(); },
                      .microphone = [](const auto&) { return std::make_shared<int>(); },
                      .speaker = [](const auto&) { return std::make_shared<int>(); },
                      .voice = [](const auto&) { return std::make_shared<int>(); }}};
}

// A computer with a program that runs on it. Settings stay when it starts again.
struct Machine {
  std::mutex mutex;
  Settings settings;
  std::uint16_t port;
  std::uint16_t other;
  std::atomic<int> pictures{};
  std::atomic<int> failed{};
  std::optional<clipboard::Content> copied;
  std::optional<Node> node;

  Machine(const std::string& name, const std::uint16_t own, const std::uint16_t theirs)
      : settings{.secret = net::makeKeyPair().secret, .name = name, .known = {}}, port{own},
        other{theirs} {
    start();
  }

  [[nodiscard]] net::Key key() const { return net::keyPairFrom(settings.secret).open; }

  void start() {
    node.emplace(settings, Node::Parts{.onChange = [] {},
                                       .onPicture = [this](const net::Key&,
                                                           const video::Picture&) { ++pictures; },
                                       .onCopied =
                                           [this](clipboard::Content content) {
                                             const std::lock_guard lock{mutex};
                                             copied = std::move(content);
                                           },
                                       .onSettings =
                                           [this](const Settings& changed) {
                                             const std::lock_guard lock{mutex};
                                             settings = changed;
                                           },
                                       .onFailed = [this](const std::string&) { ++failed; },
                                       .port = port,
                                       .portOfOthers = other,
                                       .session = fakeParts});
    node->setScreens({{.id = 7, .name = "Main", .pixels = {320, 180}, .place = {320, 180}}});
  }

  // What this one knows about another.
  Computer sees(const Machine& machine) const {
    const auto all = node->computers();
    const auto found = std::ranges::find(all, machine.key(), &Computer::key);
    return found == all.end() ? Computer{} : *found;
  }
};

bool eventually(const std::function<bool()>& happened) {
  for (const auto end = net::Clock::now() + 15s; net::Clock::now() < end;) {
    if (happened()) {
      return true;
    }
    std::this_thread::sleep_for(5ms);
  }
  return false;
}

struct Two {
  Machine desk{"Desk", kDesk, kLaptop};
  Machine laptop{"Laptop", kLaptop, kDesk};

  void pair() {
    laptop.node->call("127.0.0.1");
    REQUIRE(eventually([&] {
      return desk.sees(laptop).stage == Stage::showCode &&
             laptop.sees(desk).stage == Stage::typeCode;
    }));
    laptop.node->enter(desk.key(), desk.sees(laptop).code);
    desk.node->approve(laptop.key());
    REQUIRE(eventually([&] {
      return desk.sees(laptop).stage == Stage::connected &&
             laptop.sees(desk).stage == Stage::connected;
    }));
  }
};

} // namespace

TEST_CASE("two computers pair, and remember it") {
  Two two;
  two.pair();
  CHECK(two.desk.sees(two.laptop).name == "Laptop");
  CHECK(two.laptop.sees(two.desk).known);
  two.laptop.node->hangUp(two.desk.key());
  CHECK(eventually([&] { return two.desk.sees(two.laptop).stage == Stage::away; }));
  // By where it was the last time, and without a code.
  two.laptop.node->call(two.desk.key());
  CHECK(eventually([&] { return two.laptop.sees(two.desk).stage == Stage::connected; }));
}

TEST_CASE("a wrong code or nobody there leaves nothing behind") {
  Two two;
  two.laptop.node->call("127.0.0.1");
  REQUIRE(eventually([&] { return two.laptop.sees(two.desk).stage == Stage::typeCode; }));
  two.laptop.node->enter(two.desk.key(), "wrong");
  CHECK(eventually([&] { return two.desk.node->computers().empty(); }));
  CHECK(eventually([&] { return two.laptop.node->computers().empty(); }));
  CHECK(two.laptop.failed == 1);
  two.laptop.node->call("no such computer");
  CHECK(eventually([&] { return two.laptop.failed == 2; }));
  CHECK(eventually([&] { return two.laptop.node->computers().empty(); }));
}

TEST_CASE("one uses the other after it was allowed, also after a lost connection") {
  Two two;
  two.pair();
  two.laptop.node->use(two.desk.key(), {});
  REQUIRE(eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
  CHECK(two.laptop.pictures == 0);
  two.desk.node->answer(two.laptop.key(), true);
  CHECK(eventually([&] {
    return two.laptop.pictures > 0 && two.desk.sees(two.laptop).controlsUs &&
           two.laptop.sees(two.desk).watched == 7;
  }));

  SUBCASE("the one that uses it starts again by itself") {
    const int before = two.laptop.pictures;
    two.desk.node->act(two.laptop.key(), [](auto&, net::Link& link) { link.close(); });
    CHECK(eventually([&] { return two.laptop.pictures > before; }));
  }
  SUBCASE("what was said stays") {
    two.laptop.node->act(two.desk.key(),
                         [](auto& session, auto& link) { session.say("hello", link); });
    REQUIRE(eventually([&] { return two.desk.sees(two.laptop).said.size() == 1; }));
    const int before = two.laptop.pictures;
    two.laptop.node->act(two.desk.key(), [](auto&, net::Link& link) { link.close(); });
    CHECK(eventually([&] { return two.laptop.pictures > before; }));
    const auto isThere = [](const Computer& computer) {
      return computer.stage == Stage::connected && computer.said.size() == 1;
    };
    const auto isBack = [&] {
      return isThere(two.laptop.sees(two.desk)) && isThere(two.desk.sees(two.laptop));
    };
    CHECK(eventually(isBack));
  }
  SUBCASE("until it does not want to any more") {
    two.laptop.node->stopUsing(two.desk.key());
    CHECK(eventually([&] { return !two.desk.sees(two.laptop).controlsUs; }));
    two.desk.node->act(two.laptop.key(), [](auto&, net::Link& link) { link.close(); });
    CHECK(eventually([&] { return two.laptop.sees(two.desk).stage == Stage::away; }));
    std::this_thread::sleep_for(100ms);
    CHECK(two.laptop.sees(two.desk).stage == Stage::away);
  }
  SUBCASE("or the other one ends it") {
    two.desk.node->answer(two.laptop.key(), false);
    CHECK(eventually([&] { return two.laptop.sees(two.desk).ours == Access::refused; }));
    CHECK(!two.desk.sees(two.laptop).controlsUs);
  }
}

TEST_CASE("a trusted computer can come in without asking, also after a restart") {
  Two two;
  two.pair();
  two.desk.node->changeSettings(
      [key = two.laptop.key()](Settings& settings) { settings.find(key)->withoutAsking = true; });
  REQUIRE(eventually([&] { return two.desk.sees(two.laptop).withoutAsking; }));
  two.desk.node.reset();
  CHECK(eventually([&] { return two.laptop.sees(two.desk).stage == Stage::away; }));
  two.laptop.node->use(two.desk.key(), {});
  two.desk.start();
  CHECK(eventually([&] { return two.laptop.pictures > 0; }));
}

TEST_CASE("copied content goes to a computer that is used, and back") {
  Two two;
  two.pair();
  const clipboard::Content content{{{"text/plain", {std::byte{'h'}, std::byte{'i'}}}}};
  two.laptop.node->sendCopied(content); // Nobody uses anything yet.
  two.laptop.node->use(two.desk.key(), {});
  REQUIRE(eventually([&] { return two.desk.sees(two.laptop).theirs == Access::asked; }));
  two.desk.node->answer(two.laptop.key(), true);
  REQUIRE(eventually([&] { return two.laptop.pictures > 0; }));
  const auto arrived = [&](Machine& machine) {
    const std::lock_guard lock{machine.mutex};
    return machine.copied == content;
  };
  CHECK(!arrived(two.desk));
  two.laptop.node->sendCopied(content);
  CHECK(eventually([&] { return arrived(two.desk); }));
  two.desk.node->sendCopied(content);
  CHECK(eventually([&] { return arrived(two.laptop); }));
}
