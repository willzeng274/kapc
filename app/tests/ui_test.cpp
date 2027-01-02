#include "person.hpp"
#include "ui/application.hpp"
#include "ui/remote_screen.hpp"
#include "ui/windows.hpp"

#include <input/native.hpp>

#include <doctest/doctest.h>

#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>

#include <filesystem>
#include <fstream>
#include <random>
#include <set>

namespace {

// What another computer does with this one.
struct Hands {
  std::mutex mutex;
  std::set<input::Key> keys;
  std::set<input::Button> buttons;
  bool isThere{};
  std::optional<desktop::PointerPlace> pointer;
  std::optional<desktop::Pointer> shape;
};

class Pretend final : public input::Injector::Native {
public:
  explicit Pretend(Hands& hands) : hands_{hands} {
    set([](Hands& each) { each.isThere = true; });
  }
  ~Pretend() override {
    set([](Hands& each) { each.isThere = false; });
  }
  void move(const double x, const double y, const std::set<input::Button>&) override {
    set([&](Hands& each) {
      if (each.pointer) {
        each.pointer->x = x;
        each.pointer->y = y;
      }
    });
  }
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(const input::Button button, const bool down, int) override {
    set([&](Hands& each) {
      down ? static_cast<void>(each.buttons.insert(button))
           : static_cast<void>(each.buttons.erase(button));
    });
  }
  void scroll(int, int, bool) override {}
  void key(int, const input::Key key, const bool down, bool) override {
    set([&](Hands& each) {
      down ? static_cast<void>(each.keys.insert(key)) : static_cast<void>(each.keys.erase(key));
    });
  }

private:
  void set(const auto& change) {
    const std::scoped_lock lock{hands_.mutex};
    change(hands_);
  }
  Hands& hands_;
};

// A whole program with its windows, on this computer but without its devices.
struct Computer {
  QTemporaryDir folder;
  Hands hands;
  std::unique_ptr<ui::Application> program;
  std::uint16_t port;
  std::uint16_t other;
  std::string name;

  Computer(std::string called, const std::uint16_t own, const std::uint16_t theirs)
      : port{own}, other{theirs}, name{std::move(called)} {
    auto settings = app::load(file()).settings;
    settings.name = name;
    app::save(settings, file());
    start();
  }
  [[nodiscard]] std::filesystem::path file() const {
    return std::filesystem::path{folder.path().toStdU16String()} / "settings";
  }
  void start() {
    const auto silence = [](const auto&) { return std::make_shared<int>(); };
    program = std::make_unique<ui::Application>(ui::Application::Options{
        .folder = file().parent_path(),
        .port = port,
        .portOfOthers = other,
        .session = [this] { return parts(); },
        .screens =
            [] {
              return std::vector<video::Screen>{
                  {.id = 7, .name = "Main", .pixels = {640, 360}, .place = {640, 360}},
                  {.id = 8,
                   .name = "Side",
                   .pixels = {640, 360},
                   .left = 640,
                   .place = {640, 360}}};
            },
        .needs = [] { return std::vector<desktop::Need>{}; },
        .callDevices = {.speaker = silence, .microphone = silence},
        .usesTailscale = false});
    program->window()->show();
  }
  session::Session::Parts parts() {
    const auto silence = [](const auto&) { return std::make_shared<int>(); };
    return {
        .wake = {},
        .onPicture = {},
        .take =
            [](const auto& wanted, const auto& onPicture) {
              std::vector<std::uint32_t> pixels(640 * 360,
                                                wanted.screen == 7 ? 0xFF2F5D8A : 0xFF8A5D2F);
              onPicture(video::fromPixels(pixels, {640, 360}));
              return std::make_shared<session::ScreenHost::Pictures>();
            },
        .makeInjector = [this] { return input::Injector{std::make_unique<Pretend>(hands)}; },
        .look =
            [this] {
              const std::scoped_lock lock{hands.mutex};
              return hands.shape;
            },
        .whereIsPointer =
            [this] {
              const std::scoped_lock lock{hands.mutex};
              return hands.pointer;
            },
        .devices = {.system = silence, .microphone = silence, .speaker = silence, .voice = silence},
        .lookForPerson = [] { return std::nullopt; }};
  }
  [[nodiscard]] Person person() const { return Person{program->window()}; }
  // In front of the bar above all other windows. Fails the test if there is none.
  [[nodiscard]] Person atBar() const {
    ui::FloatingWindow* shown = nullptr;
    waitFor([&] {
      for (auto* const window : QGuiApplication::allWindows()) {
        auto* const each = qobject_cast<ui::FloatingWindow*>(window);
        shown = each != nullptr && each->isFloating() &&
                        each->property("place").toInt() != ui::FloatingWindow::Beside &&
                        qmlEngine(each) == qmlEngine(program->window())
                    ? each
                    : shown;
      }
      return shown != nullptr;
    });
    REQUIRE(shown != nullptr);
    return Person{shown};
  }
};

struct Two {
  std::uint16_t port{static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000)};
  Computer desk{"Desk", port, static_cast<std::uint16_t>(port + 1)};
  Computer laptop{"Laptop", static_cast<std::uint16_t>(port + 1), port};

  void pair() {
    auto atLaptop = laptop.person();
    auto atDesk = desk.person();
    atLaptop.takePicture("empty");
    atLaptop.press("Add device");
    atLaptop.takePicture("add");
    laptop.program->program().setTailnet(
        {{.name = "phone", .addresses = {"phone.example.ts.net"}},
         {.name = "tower", .addresses = {"tower.example.ts.net"}, .isOnline = true}});
    atLaptop.press("Add manually: Tailscale");
    CHECK(waitFor([&] { return atLaptop.sees("Tailscale device") && atLaptop.sees("tower"); }));
    atLaptop.takePicture("add tailscale");
    atLaptop.press("Add manually: LAN");
    atLaptop.type("Address or invitation", "127.0.0.1");
    atLaptop.hold(Qt::Key_Return);
    REQUIRE(waitFor([&] { return atDesk.sees("Approve") && atLaptop.sees("Pairing code"); }));
    atDesk.takePicture("approve");
    const auto code = desk.program->program().pairing()->code();
    CHECK(waitFor([&] { return atDesk.sees("Pairing code " + code); }));
    // Without a click, because the cursor has to be there already.
    // Both windows are in this program, and only one of them can have the keyboard.
    laptop.program->window()->requestActivate();
    REQUIRE(waitFor([&] { return atLaptop.canTypeInto("Pairing code"); }));
    for (const auto digit : code) {
      atLaptop.hold(static_cast<Qt::Key>(digit.unicode()));
    }
    atLaptop.takePicture("code");
    atLaptop.press("Pair");
    atDesk.press("Approve");
    REQUIRE_MESSAGE(waitFor([&] { return atLaptop.sees("Control screen"); }),
                    "laptop: ", atLaptop.everything().toStdString(),
                    "desk: ", atDesk.everything().toStdString());
    atLaptop.hold(Qt::Key_Escape);
  }
};

} // namespace

TEST_CASE("two people pair their computers, and one uses the other") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atLaptop.takePicture("devices");

  atLaptop.press("Device settings");
  atLaptop.takePicture("device");
  atLaptop.press("Close");
  atLaptop.press("Settings");
  atLaptop.takePicture("settings");
  atLaptop.scroll(-2000);
  atLaptop.takePicture("settings end");
  atLaptop.press("Close settings");

  atLaptop.press("Control screen");
  atLaptop.takePicture("asking");
  REQUIRE(waitFor([&] { return atDesk.sees("Allow"); }));
  atDesk.takePicture("request");
  atDesk.press("Allow");
  CHECK(waitFor([&] {
    auto* const used = two.laptop.program->program().used();
    return used != nullptr && used->state() == view::Device::State::Shown;
  }));
  atLaptop.takePicture("session");
  auto atViewerBar = two.laptop.atBar();
  auto atHostBar = two.desk.atBar();
  atViewerBar.takePicture("viewer bar");
  atHostBar.takePicture("host bar");
  atViewerBar.press("Stream settings");
  atLaptop.takePicture("stream");
  atViewerBar.press("Messages and files");
  atLaptop.type("Write a message", "hello there");
  atLaptop.hold(Qt::Key_Return);
  CHECK_MESSAGE(waitFor([&] { return atDesk.sees("New message from Laptop"); }),
                "laptop: ", atLaptop.everything().toStdString());
  atDesk.takePicture("toast");
  atDesk.press("Open");
  CHECK(waitFor([&] { return atDesk.sees("hello there"); }));
  atDesk.takePicture("talk");
  atHostBar.press("Pause sharing");
  CHECK(waitFor([&] { return atLaptop.sees("Desk paused sharing"); }));
  atLaptop.takePicture("held back");
}

TEST_CASE("a question comes up without taking the keyboard from another program") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atLaptop.window()->requestActivate();
  REQUIRE(waitFor([&] { return atLaptop.window()->isActive(); }));
  bool wasActive = false;
  QObject::connect(atDesk.window(), &QWindow::activeChanged, atDesk.window(),
                   [&] { wasActive |= atDesk.window()->isActive(); });
  SUBCASE("also when its window is closed") {
    atDesk.window()->hide();
  }
  SUBCASE("while its window is open") {}
  const bool isShown = atDesk.window()->isVisible();
  atLaptop.press("Control screen");
  REQUIRE(waitFor([&] { return atDesk.sees("Allow Laptop to use this device?"); }));
  atDesk.takePicture("question above");
  atDesk.press("Allow");
  CHECK(waitFor([&] { return two.desk.program->program().users()->rowCount() == 1; }));
  CHECK(waitFor([&] { return !atDesk.sees("Allow"); }));
  CHECK(!wasActive);
  CHECK(atDesk.window()->isVisible() == isShown);
}

TEST_CASE("Escape declines a request, and Return does not answer it") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atLaptop.press("Control screen");
  REQUIRE(waitFor([&] { return atDesk.sees("Allow"); }));
  atDesk.window()->requestActivate(); // Then the question is in the window.
  REQUIRE(waitFor([&] { return atDesk.window()->isActive() && atDesk.sees("Allow"); }));
  atDesk.hold(Qt::Key_Return);
  atDesk.hold(Qt::Key_Space);
  CHECK(atDesk.sees("Allow"));
  CHECK(two.desk.program->program().users()->rowCount() == 0);
  atDesk.hold(Qt::Key_Escape);
  CHECK(waitFor([&] { return atLaptop.sees("Desk declined the session"); }));
  atLaptop.takePicture("declined");
  atLaptop.press("Dismiss");
  CHECK(waitFor([&] { return !atLaptop.sees("Desk declined the session"); }));
}

TEST_CASE("whoever waits for an answer can stop waiting") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atLaptop.press("Control screen");
  REQUIRE(waitFor([&] { return atDesk.sees("Allow"); }));
  REQUIRE(waitFor([&] { return atLaptop.sees("Waiting for the other side…"); }));
  // The button that asked was under the mouse, and is gone.
  QTest::qWait(600);
  CHECK(!atLaptop.sees("View and control this device"));
  atLaptop.takePicture("waiting");
  atLaptop.press("Cancel");
  CHECK(waitFor([&] { return two.laptop.program->program().used() == nullptr; }));
  CHECK(waitFor([&] { return atLaptop.sees("Control screen"); }));
  CHECK(waitFor([&] { return !atDesk.sees("Allow"); })); // Nobody is asked any more.
}

TEST_CASE("the window stays open during a session, and says why") {
  Two two;
  auto atLaptop = two.laptop.person();
  two.pair();
  atLaptop.press("Control screen");
  two.desk.person().press("Allow");
  REQUIRE(waitFor([&] { return two.laptop.program->program().used() != nullptr; }));
  two.laptop.program->window()->close();
  CHECK(two.laptop.program->window()->isVisible());
  CHECK(waitFor(
      [&] { return atLaptop.sees("End or decline the current session before closing kapc."); }));
  // Unless all of it should end, for example because the computer restarts.
  QEvent quit{QEvent::Quit};
  static_cast<QObject*>(two.laptop.program.get())->eventFilter(qGuiApp, &quit);
  CHECK(two.laptop.program->window()->close());
}

TEST_CASE("someone calls, and is muted and heard") {
  Two two;
  two.pair();
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  atLaptop.press("Call");
  CHECK(two.laptop.atBar().sees("Cancel"));
  two.laptop.atBar().takePicture("calling");
  REQUIRE(waitFor([&] { return atDesk.sees("Laptop is calling"); }));
  atDesk.takePicture("ringing");
  atDesk.press("Join");
  auto& ours = *two.laptop.program->program().call();
  auto& theirs = *two.desk.program->program().call();
  REQUIRE(waitFor([&] { return ours.isIn() && theirs.others()->rowCount() == 1; }));
  CHECK(ours.isMuted());
  CHECK(!atDesk.sees("Laptop is calling"));

  auto atBar = two.laptop.atBar();
  atBar.press("Turn your microphone on");
  CHECK(waitFor([&] { return !ours.isMuted(); }));
  auto atOther = two.desk.atBar();
  atOther.press("Mute Laptop for everyone");
  CHECK(waitFor([&] { return ours.isMuted(); }));
  CHECK(waitFor([&] { return atLaptop.sees("Someone in the call muted you"); }));
  atBar.takePicture("call");
  atLaptop.takePicture("devices in a call");
  atOther.press("Leave");
  CHECK(waitFor([&] { return !ours.isIn() && !theirs.isIn(); }));

  atLaptop.press("Call");
  REQUIRE(waitFor([&] { return atDesk.sees("Laptop is calling"); }));
  atDesk.press("Decline");
  CHECK(waitFor([&] { return atLaptop.sees("Desk declined the call"); }));
}

TEST_CASE("exactly one mouse pointer can be seen while a computer is used") {
  Two two;
  const auto change = [&](const auto& how) {
    const std::scoped_lock lock{two.desk.hands.mutex};
    how(two.desk.hands);
  };
  change([](Hands& hands) {
    hands.pointer = desktop::PointerPlace{.x = 320, .y = 90};
    hands.shape = desktop::Pointer{
        .width = 12, .height = 18, .pixels = std::vector<std::uint32_t>(12 * 18, 0xFFE0E0E0)};
  });
  auto atLaptop = two.laptop.person();
  two.pair();
  atLaptop.press("Control screen");
  two.desk.person().press("Allow");
  auto& program = two.laptop.program->program();
  REQUIRE(waitFor([&] {
    return program.used() != nullptr && program.used()->state() == view::Device::State::Shown;
  }));
  auto* const window = two.laptop.program->window();
  auto* const screen = window->findChild<ui::RemoteScreen*>();
  REQUIRE(screen != nullptr);
  const auto isOurs = [&] {
    return !screen->showsPointer() && screen->cursor().shape() == Qt::BitmapCursor;
  };
  const auto isOther = [&] {
    return screen->showsPointer() && screen->cursor().shape() == Qt::BlankCursor;
  };
  const auto isHidden = [&] {
    return !screen->showsPointer() && screen->cursor().shape() == Qt::BlankCursor;
  };
  const auto moveTo = [&](const double x, const double y) {
    QTest::mouseMove(window,
                     screen->mapToScene({x * screen->width(), y * screen->height()}).toPoint());
  };

  const auto isUsedHere = [&] {
    return screen->showsPointer() && screen->cursor().shape() == Qt::ArrowCursor;
  };
  window->requestActivate();
  REQUIRE(waitFor([&] { return program.used()->isDriven(); }));
  CHECK(waitFor(isOther)); // Before we ever moved it.
  CHECK(program.message() == "gives your mouse back");
  CHECK(screen->pointerAt().x() == doctest::Approx(0.5).epsilon(0.01));
  atLaptop.takePicture("pointer of the other one");
  moveTo(0.3, 0.3);
  moveTo(0.4, 0.4);
  CHECK(isOurs()); // At once.
  CHECK(waitFor([&] {
    bool isThere = false;
    change([&](const Hands& hands) { isThere = std::abs(hands.pointer->x - 256) < 2; });
    return isThere;
  }));
  QTest::qWait(300);
  CHECK(isOurs());

  change([](Hands& hands) { hands.pointer->isHidden = true; });
  CHECK(waitFor(isHidden));
  change([](Hands& hands) { hands.pointer->isHidden = false; });
  CHECK(waitFor(isOurs));

  change([](Hands& hands) { hands.pointer->x = 64; }); // Whoever sits there.
  CHECK(waitFor(isOther));
  moveTo(0.6, 0.6);
  CHECK(isOurs());

  change([](Hands& hands) { hands.pointer->isHidden = true; });
  CHECK(waitFor(isHidden));
  moveTo(0.55, 0.55);
  CHECK(waitFor(isHidden)); // A program there hides it, also while it moves.
  change([](Hands& hands) { hands.pointer->isHidden = false; });
  CHECK(waitFor(isOurs));

  // Without the mouse there, that of this computer is an ordinary one, and moves nothing there.
  program.act(app::Action::control);
  CHECK(waitFor(isUsedHere));
  CHECK(waitFor([&] { return !program.used()->controls(); }));
  const auto placeThere = [&] {
    double x = 0;
    change([&](const Hands& hands) { x = hands.pointer->x; });
    return x;
  };
  const double before = placeThere();
  moveTo(0.2, 0.2);
  QTest::qWait(200);
  CHECK(placeThere() == before);

  // A click takes both again.
  const auto click = [&] {
    QTest::mouseClick(window, Qt::LeftButton, {},
                      screen->mapToScene({screen->width() / 2, screen->height() / 2}).toPoint());
  };
  click();
  REQUIRE(waitFor([&] { return program.used()->isDriven(); }));
  double to = 0.5;
  CHECK(waitFor([&] { // The other computer has to allow it first.
    moveTo(to = to == 0.5 ? 0.6 : 0.5, 0.5);
    return isOurs() && std::abs(placeThere() - to * 640) < 2;
  }));
  moveTo(0.3, 0.5);
  moveTo(0, 0.5); // What is at the edge there can be reached.
  CHECK(waitFor([&] { return placeThere() < 1; }));

  // Writing a message needs the keyboard here.
  atLaptop.hold(Qt::Key_A);
  CHECK(waitFor([&] { return program.used()->isDriven(); }));
  emit program.talkAsked();
  atLaptop.type("Write a message", "hello");
  CHECK(waitFor([&] { return !program.used()->isDriven(); }));
  emit program.talkAsked();
  click();
  CHECK(waitFor([&] { return program.used()->isDriven(); }));

  program.used()->setPaused(true);
  CHECK(waitFor([&] { return screen->cursor().shape() == Qt::ArrowCursor; }));
  CHECK(!screen->showsPointer());
}

TEST_CASE("a session does not move or resize anything while it goes on") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atLaptop.press("Control screen");
  atDesk.press("Allow");
  auto& program = two.laptop.program->program();
  REQUIRE(waitFor([&] {
    return program.used() != nullptr && program.used()->state() == view::Device::State::Shown;
  }));
  // The one that is used cannot use the other one at the same time.
  atDesk.press("Control screen");
  CHECK(two.desk.program->program().used() == nullptr);

  // Pictures get smaller while the network is slow.
  auto* const window = two.laptop.program->window();
  const auto place = window->geometry();
  program.used()->show(
      video::fromPixels(std::vector<std::uint32_t>(320 * 180, 0xFF2F5D8A), {320, 180}));
  CHECK(window->geometry() == place);

  // A hint is beside the bar, so everything in the bar can still be pressed.
  auto atBar = two.laptop.atBar();
  atBar.hover("Control Desk");
  ui::FloatingWindow* hint = nullptr;
  CHECK(waitFor([&] {
    for (auto* const each : QGuiApplication::allWindows()) {
      auto* const floating = qobject_cast<ui::FloatingWindow*>(each);
      if (floating != nullptr && floating->isFloating() &&
          floating->property("place").toInt() == ui::FloatingWindow::Beside) {
        hint = floating;
      }
    }
    return hint != nullptr;
  }));
  REQUIRE(hint != nullptr);
  CHECK(!hint->geometry().intersects(atBar.window()->geometry()));
  atBar.press("Control Desk");
  CHECK(waitFor([&] { return program.used()->isDriven(); }));
  atBar.press("Use this computer");
  CHECK(waitFor([&] { return !program.used()->controls() && !program.used()->isDriven(); }));
  CHECK(window->geometry() == place);
}

TEST_CASE("a message can have several lines, and there is no toast for one that is seen") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  atDesk.press("Message");
  atLaptop.press("Message");
  atLaptop.type("Write a message", "one");
  atLaptop.hold(Qt::Key_Return, Qt::ShiftModifier);
  for (const auto key : {Qt::Key_T, Qt::Key_W, Qt::Key_O}) {
    atLaptop.hold(key);
  }
  atLaptop.takePicture("lines");
  atLaptop.hold(Qt::Key_Return);
  CHECK(waitFor([&] { return atDesk.sees("one\ntwo"); }));
  CHECK(!atDesk.sees("New message from Laptop"));
}

TEST_CASE("everything can be reached in a small window") {
  Two two;
  auto atLaptop = two.laptop.person();
  two.laptop.program->window()->resize(480, 400);
  two.pair();
  atLaptop.takePicture("small devices");
  atLaptop.press("Device settings");
  atLaptop.takePicture("small device");
  atLaptop.press("Close");
  atLaptop.press("Settings");
  atLaptop.takePicture("small settings");
  atLaptop.press("Close settings");
  atLaptop.press("Message");
  CHECK(waitFor([&] { return atLaptop.sees("Send a file") && atLaptop.sees("Send message"); }));
  atLaptop.type("Write a message", "hello");
  atLaptop.press("Send message");
  atLaptop.takePicture("small talk");
  atLaptop.press("Close");
  atLaptop.press("Control screen");
  two.desk.person().press("Allow");
  CHECK(waitFor([&] { return two.laptop.atBar().sees("End"); }));
}

TEST_CASE("an invitation pairs, and each thing is asked for when it is wanted") {
  const auto port = static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
  const auto others = static_cast<std::uint16_t>(port + 1);
  Computer laptop{"Laptop", port, others};
  // Another program that made an invitation, like an agent on a server.
  std::mutex mutex;
  std::string invitation;
  net::Key found{};
  app::NodeThread agent{others,
                        {.secret = net::makeKeyPair().secret, .name = "Agent", .known = {}},
                        {},
                        {.onView =
                             [&](const app::View& view) {
                               const std::scoped_lock lock{mutex};
                               found =
                                   view.computers.empty() ? net::Key{} : view.computers.front().key;
                             },
                         .onPicture = [](const auto&, const auto&) {},
                         .onCopied = [](const auto&) {},
                         .onSettings = [](const auto&) {},
                         .onTalk = [](const auto&, const auto&) {},
                         .onNotice = [](const auto&) {},
                         .portOfOthers = port,
                         .session = [&] { return laptop.parts(); }}};
  agent.tell([&](app::Node& node) {
    node.invite({"localhost"}, std::chrono::minutes{1}, [&](const auto& made) {
      const std::scoped_lock lock{mutex};
      invitation = session::toText(made);
    });
  });
  const auto locked = [&](const auto& what) {
    const std::scoped_lock lock{mutex};
    return what();
  };
  REQUIRE(waitFor([&] { return locked([&] { return !invitation.empty(); }); }));

  auto atLaptop = laptop.person();
  atLaptop.press("Add a device");
  SUBCASE("half of one is explained") {
    atLaptop.type("Address or invitation", QString::fromStdString(invitation.substr(0, 60)));
    atLaptop.press("Pair");
    CHECK(
        waitFor([&] { return atLaptop.sees("This invitation is not complete. Copy all of it."); }));
  }
  SUBCASE("one for another relay says which") {
    auto other = *session::toInvitation(invitation);
    other.relay = "https://relay.example.org/";
    atLaptop.type("Address or invitation", QString::fromStdString(session::toText(other)));
    atLaptop.press("Pair");
    CHECK(waitFor([&] {
      return atLaptop.sees("This invitation needs the relay https://relay.example.org/. Enter it "
                           "in the settings under Relay for invitations, and paste the invitation "
                           "again.");
    }));
  }
  SUBCASE("all of it works") {
    atLaptop.type("Address or invitation", QString::fromStdString(invitation));
    atLaptop.press("Pair");
    REQUIRE(waitFor([&] { return atLaptop.sees("Agent"); }));
    REQUIRE(waitFor([&] { return locked([&] { return found != net::Key{}; }); }));
    agent.tell([&](app::Node& node) { node.use(locked([&] { return found; })); });

    REQUIRE(waitFor([&] { return atLaptop.sees("Allow Agent to see this screen?"); }));
    atLaptop.takePicture("question");
    atLaptop.press("Allow");
    REQUIRE(waitFor([&] { return atLaptop.sees("Allow Agent to use the mouse and keyboard?"); }));
    CHECK(!laptop.hands.isThere);
    atLaptop.press("Decline");
    CHECK(waitFor([&] { return !atLaptop.sees("Allow Agent to use the mouse and keyboard?"); }));
    CHECK(!laptop.hands.isThere);
    const auto& known = laptop.program->program().preferences()->settings().known;
    REQUIRE(known.size() == 1);
    CHECK(known.front().may == session::May{.mouse = false, .keys = false, .clipboard = false});
  }
}

TEST_CASE("someone stops everyone who uses their computer, and lets them back in") {
  Two two;
  auto atLaptop = two.laptop.person();
  auto atDesk = two.desk.person();
  two.pair();
  const auto isUsing = [&] {
    auto* const used = two.laptop.program->program().used();
    return used != nullptr && used->state() == view::Device::State::Shown;
  };
  atLaptop.press("Control screen");
  atDesk.press("Allow");
  REQUIRE(waitFor(isUsing));

  // The keys only take the mouse and the keyboard, and the same button gives them back.
  auto atBar = two.desk.atBar();
  REQUIRE(two.desk.program->program().toggleInput());
  CHECK(waitFor([&] { return !two.desk.hands.isThere && atBar.sees("Laptop can only watch"); }));
  CHECK(isUsing());
  atBar.takePicture("only watches");
  atBar.press("Let Laptop use the mouse and keyboard");
  CHECK(waitFor([&] { return two.desk.hands.isThere; }));
  atBar.press("Take back the mouse and keyboard");
  CHECK(waitFor([&] { return !two.desk.hands.isThere; }));

  atDesk.takePicture("someone uses it");
  atDesk.press("Stop everyone");
  CHECK(waitFor([&] { return atDesk.sees("Stopped. Nobody can use this computer."); }));
  CHECK(waitFor([&] { return !isUsing(); }));
  atDesk.takePicture("stopped");
  atDesk.press("Allow again");
  CHECK(waitFor([&] { return !atDesk.sees("Stopped. Nobody can use this computer."); }));
  CHECK(!two.desk.program->program().isStopped());
}

TEST_CASE("nothing that is written is cut off") {
  Two two;
  two.pair();
  auto atLaptop = two.laptop.person();
  auto* const window = two.laptop.program->window();
  window->resize(480, 400);
  const auto texts = [](const QQuickWindow& in) {
    std::vector<QQuickItem*> all{in.contentItem()};
    for (std::size_t at = 0; at < all.size(); ++at) {
      for (auto* const each : all[at]->childItems()) {
        if (each->isVisible()) {
          all.push_back(each);
        }
      }
    }
    std::erase_if(all, [](const auto* each) { return !each->property("truncated").isValid(); });
    return all;
  };
  const auto cutOff = [&](const QQuickWindow& in) {
    QStringList found;
    for (const auto* const each : texts(in)) {
      // What an empty field suggests may be longer than the field.
      const bool isSuggestion = each->parentItem()->property("placeholderText").isValid();
      if (each->property("truncated").toBool() && !isSuggestion) {
        found.push_back(each->property("text").toString());
      }
    }
    return found;
  };

  atLaptop.press("Settings");
  atLaptop.scroll(-400);
  atLaptop.hover("Save the log");
  QQuickItem* hint = nullptr;
  CHECK(waitFor([&] {
    for (auto* const each : texts(*window)) {
      if (each->property("text").toString().startsWith("One file in")) {
        hint = each;
      }
    }
    return hint != nullptr;
  }));
  REQUIRE(hint != nullptr);
  atLaptop.takePicture("long hint");
  CHECK(QRectF{window->contentItem()->boundingRect()}.contains(
      hint->mapRectToScene(hint->boundingRect())));
  CHECK(cutOff(*window).join(", ").toStdString() == "");
  atLaptop.press("Close settings");

  atLaptop.press("Control screen");
  two.desk.person().press("Allow");
  auto& program = two.laptop.program->program();
  REQUIRE(waitFor([&] {
    return program.used() != nullptr && program.used()->state() == view::Device::State::Shown;
  }));
  auto atBar = two.laptop.atBar();
  const auto before = atBar.window()->geometry();
  const auto warn = [&](const QString& what) {
    QQmlProperty{atBar.window(), "note"}.write(what); // In place of what is wrong now.
    atBar.takePicture("warning " + QString::number(what.size()));
    CHECK(atBar.sees(what));
    CHECK(atBar.sees("End"));
    CHECK(cutOff(*atBar.window()).join(", ").toStdString() == "");
    CHECK(waitFor([&] {
      const auto now = atBar.window()->geometry();
      return now.bottom() == before.bottom() && now.center().x() == before.center().x();
    }));
  };
  warn("Delayed by 300 ms");
  warn("Slow: both are on 2.4 GHz Wi-Fi, try 5 GHz");
  warn(
      "The person who uses \"The old computer in the living room\" does not allow control yet, and "
      "has to do that there");
}

// Someone has to read all of a command before they allow it, and still see the buttons.
TEST_CASE("a long command can be read before it is allowed") {
  const auto port = static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000);
  const Computer desk{"Desk", port, static_cast<std::uint16_t>(port + 1)};
  std::string command;
  while (command.size() < 1500) {
    command += "cmake --build build/debug && ";
  }
  const app::View view{.computers = {{.key = net::makeKeyPair().open,
                                      .name = "Kap",
                                      .known = true,
                                      .stage = app::Stage::connected,
                                      .wantsShell = command}},
                       .settings = {.known = {}}};
  desk.program->program().set(view);
  const auto person = desk.person();
  CHECK(person.sees("Allow Kap to run commands?"));
  CHECK(person.sees(QString::fromStdString(command)));
  CHECK(person.sees("Allow"));
}

TEST_CASE("the bar is on the same screen as kapc and stays inside of it") {
  Two two;
  two.pair();
  two.laptop.person().press("Control screen");
  auto atDesk = two.desk.person();
  REQUIRE(waitFor([&] { return atDesk.sees("Allow"); }));
  atDesk.press("Allow");
  auto* const bar = two.laptop.atBar().window();
  const auto isInTheMiddleOf = [&](const QScreen* const screen) {
    const auto room = screen->availableGeometry();
    return room.contains(bar->geometry()) &&
           std::abs(bar->geometry().center().x() - room.center().x()) <= 1;
  };
  for (auto* const screen : QGuiApplication::screens()) {
    two.laptop.program->window()->setScreen(screen);
    two.laptop.program->window()->setPosition(screen->geometry().center());
    CHECK(waitFor([&] { return isInTheMiddleOf(screen); }));
  }
}
