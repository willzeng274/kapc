#include "machine.hpp"
#include "view/program.hpp"

#include <doctest/doctest.h>

#include <QAbstractItemModelTester>
#include <QSignalSpy>

using namespace std::chrono_literals;
using view::Device;
using view::Program;
using State = Device::State;

namespace {

// A computer with everything that its windows show, but without windows.
struct Desktop {
  Machine machine;
  Program program{[this](const auto& task) { task(machine.node()); }};

  Desktop(World& world, const std::string& name) : machine{world, name} {
    machine.onView = [this] { program.set(machine.view); };
    machine.onNotice = [this](const app::Notice& notice) { program.tell(notice); };
  }
  // The first computer in a list.
  static Device* first(QAbstractItemModel* const list) {
    return list->rowCount() == 0 ? nullptr
                                 : list->index(0, 0).data(Qt::UserRole).template value<Device*>();
  }
  [[nodiscard]] Device* other() { return first(program.devices()); }
};

struct Two {
  World world{1};
  Desktop desk{world, "Desk"};
  Desktop laptop{world, "Laptop"};

  bool eventually(const std::function<bool()>& happened) { return world.runUntil(happened, 1min); }
  void pair() {
    laptop.program.pair(QString::fromStdString(desk.machine.address()));
    REQUIRE(eventually([&] {
      return laptop.program.pairing() != nullptr && desk.program.pairing() != nullptr &&
             laptop.program.pairing()->pairing() == Device::Pairing::TypeCode &&
             desk.program.pairing()->pairing() == Device::Pairing::ShowCode;
    }));
    CHECK(!laptop.program.whyNotClose().isEmpty());
    laptop.program.pairing()->enter(desk.program.pairing()->code());
    REQUIRE(eventually(
        [&] { return laptop.program.pairing()->pairing() == Device::Pairing::Waiting; }));
    desk.program.pairing()->approve();
    REQUIRE(eventually([&] {
      return laptop.other() != nullptr && laptop.other()->isOnline() && desk.other() != nullptr &&
             desk.other()->isOnline();
    }));
    CHECK(laptop.program.pairing() == nullptr);
    CHECK(laptop.program.whyNotClose().isEmpty());
  }
  // The laptop uses the desk.
  void use() {
    laptop.other()->use();
    REQUIRE(eventually([&] { return desk.program.asking() != nullptr; }));
    CHECK(laptop.program.used()->state() == State::Asking);
    desk.program.answer(true);
    REQUIRE(eventually([&] {
      return laptop.program.used()->state() == State::Starting &&
             Desktop::first(desk.program.users()) == desk.other();
    }));
    CHECK(desk.program.asking() == nullptr);
  }
};

} // namespace

TEST_CASE("the windows show how two computers pair and use each other") {
  Two two;
  two.pair();
  CHECK(two.laptop.other()->name() == "Desk");
  CHECK(two.laptop.other()->state() == State::Unused);
  two.use();
  auto& used = *two.laptop.program.used();
  auto& user = *two.desk.other();

  SUBCASE("pausing") {
    CHECK(two.laptop.program.act(app::Action::pause));
    CHECK(two.eventually([&] { return used.state() == State::Paused && user.pausedItself(); }));
    user.setHeldBack(true);
    CHECK(two.eventually([&] { return user.isHeldBack(); }));
    used.setPaused(false);
    CHECK(two.eventually([&] { return used.state() == State::HeldBack; }));
    user.setHeldBack(false);
    CHECK(two.eventually([&] { return used.state() == State::Starting; }));
  }
  SUBCASE("stopping and starting") {
    CHECK(two.desk.program.act(app::Action::show));
    CHECK(two.eventually([&] { return used.state() == State::Stopped && !user.watchesUs(); }));
    CHECK(two.laptop.program.act(app::Action::show));
    CHECK(two.eventually([&] { return used.state() == State::Starting && user.watchesUs(); }));
  }
  SUBCASE("the mouse and keyboard") {
    CHECK(two.eventually([&] { return user.controlsUs() && used.controls(); }));
    CHECK(two.desk.program.act(app::Action::control));
    CHECK(two.eventually(
        [&] { return user.keepsInput() && !user.controlsUs() && !used.mayControl(); }));
    CHECK(two.desk.program.act(app::Action::control)); // Only from here.
    CHECK(two.eventually([&] { return user.controlsUs() && used.controls(); }));
  }
  SUBCASE("another screen") {
    CHECK(two.eventually([&] { return used.screen() == 0; }));
    CHECK(used.screens() == QStringList{"Main", "Side"});
    used.nextScreen();
    CHECK(two.eventually([&] { return used.screen() == 1; }));
    used.nextScreen();
    CHECK(two.eventually([&] { return used.screen() == 0; }));
  }
  SUBCASE("a lost connection") {
    two.world.cut(two.desk.machine.host(), true);
    CHECK(two.eventually([&] { return used.state() == State::Connecting; }));
    CHECK(two.laptop.program.used() == &used);
    two.world.cut(two.desk.machine.host(), false);
    CHECK(two.eventually([&] { return used.state() == State::Starting; }));
  }
  CHECK(!two.desk.program.whyNotClose().isEmpty());

  CHECK(two.laptop.program.act(app::Action::end));
  CHECK(two.eventually([&] { return two.desk.program.whyNotClose().isEmpty(); }));
  CHECK(two.eventually([&] { return two.laptop.program.used() == nullptr; }));
  CHECK(!two.laptop.program.act(app::Action::pause));
}

TEST_CASE("the computer that is used can end it, and the other one is told") {
  Two two;
  two.pair();
  two.use();
  two.desk.other()->end();
  CHECK(two.eventually([&] { return two.laptop.program.used() == nullptr; }));
  CHECK(two.laptop.program.message() == "Desk ended the session");
  CHECK(two.desk.program.message().isEmpty());
  CHECK(two.laptop.other()->state() == State::Unused);
}

TEST_CASE("the settings of a device are for that device, and the others are for all") {
  Two two;
  two.pair();
  auto& device = *two.laptop.other();
  auto& preferences = *two.laptop.program.preferences();
  device.setName("Office");
  device.setQuality(2);
  device.setWithoutAsking(true);
  device.setStaysAwake(true);
  preferences.setPerSecond(120);
  CHECK(two.eventually([&] {
    return device.name() == "Office" && device.quality() == 2 && device.withoutAsking() &&
           device.staysAwake() && device.shownPerSecond() == 120;
  }));
  CHECK(device.perSecond() == 0);
  CHECK(device.shownQuality() == 2);
  CHECK(preferences.quality() == 4);
  device.setQuality(0);
  CHECK(two.eventually([&] { return device.shownQuality() == 4; }));

  device.forget();
  CHECK(two.eventually([&] { return two.laptop.program.devices()->rowCount() == 0; }));
  CHECK(two.eventually([&] { return two.desk.program.devices()->rowCount() == 0; }));
  CHECK(two.desk.program.message() == "Laptop removed this device. Pair again to connect.");
}

TEST_CASE("what is said appears, and shows whether it arrived") {
  Two two;
  two.pair();
  const auto text = Qt::UserRole;
  const auto arrived = Qt::UserRole + 2;
  auto* const here = two.laptop.other()->talk();
  auto* const there = two.desk.other()->talk();
  const QAbstractItemModelTester tester{here};
  const QSignalSpy inserted{here, &QAbstractItemModel::rowsInserted};
  const QSignalSpy reset{here, &QAbstractItemModel::modelReset};

  two.laptop.other()->say("  hello ");
  two.laptop.other()->say("   ");
  CHECK(two.eventually([&] { return there->rowCount() == 1; }));
  CHECK(there->index(0, 0).data(text) == "hello");
  CHECK(two.desk.program.message() == "New message from Laptop");
  CHECK(two.eventually([&] { return here->index(0, 0).data(arrived).toBool(); }));

  two.world.cut(two.desk.machine.host(), true);
  two.laptop.other()->say("are you there?");
  CHECK(two.eventually([&] { return here->rowCount() == 2; }));
  two.world.run(20s);
  CHECK(!here->index(1, 0).data(arrived).toBool());
  two.world.cut(two.desk.machine.host(), false);
  CHECK(two.eventually([&] { return here->index(1, 0).data(arrived).toBool(); }));
  CHECK(inserted.count() == 2);
  CHECK(reset.isEmpty());
}

TEST_CASE("computers nearby and in the tailnet are listed once, unless they are away or paired") {
  Two two;
  auto& program = two.laptop.program;
  const auto names = [&] {
    QStringList result;
    for (int row = 0; row < program.nearby()->rowCount(); ++row) {
      result.append(program.nearby()->index(row, 0).data(Qt::UserRole).toString());
    }
    return result;
  };
  program.look();
  CHECK(two.eventually([&] { return names() == QStringList{"Desk"}; }));
  program.setTailnet({{.name = "desk", .addresses = {"desk.example.ts.net"}, .isOnline = true},
                      {.name = "tower", .addresses = {"tower.example.ts.net"}, .isOnline = true},
                      {.name = "phone", .addresses = {"phone.example.ts.net", "100.64.0.9"}}});
  CHECK(names() == QStringList{"Desk", "tower"});
  program.pairNearby(0);
  CHECK(two.eventually([&] { return two.desk.program.pairing() != nullptr; }));
  program.pairing()->cancelPairing();
  CHECK(two.eventually([&] { return two.desk.program.pairing() == nullptr; }));
  two.pair();
  CHECK(two.eventually([&] { return names() == QStringList{"tower"}; }));
}

TEST_CASE("what Tailscale prints is understood") {
  const auto computers = view::readTailnet(R"({
    "Self": {"HostName": "me", "TailscaleIPs": ["100.64.0.1"], "UserID": 7},
    "Peer": {
      "b": {"HostName": "iPhone", "DNSName": "phone.example.ts.net.",
            "TailscaleIPs": ["100.64.0.2", "fd7a::2"], "Online": false, "OS": "iOS",
            "UserID": 7},
      "d": {"HostName": "theirs", "TailscaleIPs": ["100.64.0.4"], "OS": "iOS", "UserID": 8},
      "a": {"HostName": "Desk", "DNSName": "desk.example.ts.net.",
            "TailscaleIPs": ["100.64.0.3"], "Online": true},
      "c": {"HostName": "new"}
    }})");
  CHECK(computers ==
        std::vector<view::TailnetComputer>{
            {.name = "desk", .addresses = {"desk.example.ts.net", "100.64.0.3"}, .isOnline = true},
            {.name = "phone",
             .addresses = {"phone.example.ts.net", "100.64.0.2", "fd7a::2"},
             .isOwnPhone = true},
            {.name = "theirs", .addresses = {"100.64.0.4"}}});
  CHECK(view::readTailnet("no such command").empty());
}

TEST_CASE("what only uses others is listed last, also while it is away") {
  Two two;
  two.pair();
  const auto kindIs = [&](const Device::Kind kind) {
    return two.eventually([&] { return two.desk.other()->kind() == kind; });
  };
  CHECK(kindIs(Device::Kind::Computer));
  two.laptop.machine.node().setStatus({.system = "iOS 27.3"}, true, true); // A computer shares it.
  CHECK(kindIs(Device::Kind::Phone));
  CHECK_FALSE(two.desk.other()->onlyUses());
  two.laptop.machine.node().setStatus({.system = "iOS 27.3"}, false, false); // The app on it.
  CHECK(kindIs(Device::Kind::Remote));
  CHECK(two.desk.other()->onlyUses());

  auto view = two.desk.machine.view;
  view.computers.push_back({.key = net::makeKeyPair().open, .name = "Tower", .known = true});
  view.computers.front().stage = app::Stage::away;
  two.desk.program.set(view);
  REQUIRE(two.desk.program.devices()->rowCount() == 2);
  CHECK(two.desk.other()->name() == "Tower");
}
