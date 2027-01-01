#include <answers.hpp>
#include <calls.hpp>
#include <image/image.hpp>
#include <server.hpp>

#include <input/native.hpp>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <random>

using namespace std::chrono_literals;
using nlohmann::json;

namespace {

// What the agent did on the device.
struct Log {
  std::mutex mutex;
  std::vector<std::string> lines;
  // How the app is.
  std::atomic<bool> hasPassword{};
  std::atomic<bool> showsPassword{};
  std::atomic<bool> isLate{}; // Its button is not there yet.
  void add(const std::string& line) {
    const std::scoped_lock lock{mutex};
    lines.push_back(line);
  }
  bool has(const std::string& line) {
    const std::scoped_lock lock{mutex};
    return std::ranges::find(lines, line) != lines.end();
  }
};

class Paper final : public input::Injector::Native {
public:
  explicit Paper(Log& log) : log_{log} {}
  void move(const double x, const double y, const std::set<input::Button>& held) override {
    log_.add((held.empty() ? "move " : "drag ") + std::to_string(std::lround(x)) + " " +
             std::to_string(std::lround(y)));
  }
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(const input::Button button, const bool down, const int clicks) override {
    log_.add("button " + std::to_string(static_cast<int>(button)) + (down ? " down " : " up ") +
             std::to_string(clicks));
  }
  void scroll(const int right, const int down, bool) override {
    log_.add("scroll " + std::to_string(right) + " " + std::to_string(down));
  }
  void key(int, const input::Key key, const bool down, bool) override {
    log_.add("key " + std::to_string(key & 0xFF) + (down ? " down" : " up"));
  }
  void write(const std::string& text) override { log_.add("write " + text); }

private:
  Log& log_;
};

// An app with a field and a button that adds what is in the field.
class Notes final : public elements::Reader {
public:
  explicit Notes(Log& log) : log_{log} {}
  std::vector<elements::Window> windows() override {
    if (isClosed_) {
      return {};
    }
    std::vector<elements::Window> all{{.id = 5, .app = "Notes", .title = "All", .isFront = true}};
    if (notes_.size() > 1) {
      all.push_back({.id = 6, .app = "Notes", .title = "Too many"});
    }
    return all;
  }
  elements::Tree read(std::uint32_t) override {
    using elements::Role;
    if (isClosed_) {
      throw elements::Problem{"it is not there any more, so read the window again"};
    }
    elements::Tree tree{
        .elements = {{.id = 1, .role = Role::window, .name = "All"},
                     {.id = 2, .parent = 1, .role = Role::field, .value = text_, .canFill = true}}};
    if (!log_.isLate) {
      tree.elements.push_back(
          {.id = 3, .parent = 1, .role = Role::button, .name = "Add", .canPress = true});
    }
    if (log_.hasPassword) {
      tree.elements.push_back({.id = 4,
                               .parent = 1,
                               .role = log_.showsPassword ? Role::field : Role::password,
                               .name = "Password",
                               .value = log_.showsPassword ? password_ : std::string{},
                               .canFill = true});
    }
    for (std::uint32_t id = 10; id < 40; ++id) {
      tree.elements.push_back({.id = id, .parent = 1, .role = Role::row, .name = "An old note"});
    }
    for (std::uint32_t at = 0; at < notes_.size(); ++at) {
      tree.elements.push_back({.id = 100 + at, .parent = 1, .role = Role::row, .name = notes_[at]});
    }
    return tree;
  }
  void act(std::uint32_t, const std::uint32_t element, const elements::Act act,
           const std::string& text) override {
    if (element == 2 && act == elements::Act::fill) {
      text_ = text;
    } else if (element == 4 && act == elements::Act::fill) {
      password_ = text;
      log_.add("password " + text);
    } else if (element == 3 && act == elements::Act::press) {
      notes_.push_back(std::exchange(text_, {}));
    } else if (element == 3 && act == elements::Act::menu) {
      log_.add("menu");
    } else if (element == 10 && act == elements::Act::press) {
      isClosed_ = true;
    } else {
      throw elements::Problem{"the app cannot do this with it"};
    }
  }

  Field field(std::uint32_t, const std::uint32_t element) override {
    using elements::Role;
    return {.role = element == 4 && !log_.showsPassword ? Role::password : Role::field,
            .hasKeyboard = element == 2};
  }
  std::string keyboardOwner() override { return "field in Notes"; }
  void bringToFront(std::uint32_t) override { log_.add("front"); }

private:
  Log& log_;
  bool isClosed_{};
  std::string password_;
  std::string text_;
  std::vector<std::string> notes_;
};

// Its window, behind others.
class NotesBehind final : public behind::Hands {
public:
  explicit NotesBehind(Log& log) : log_{log} {}
  video::Picture picture(const elements::Window&) override {
    return video::fromPixels(std::vector<std::uint32_t>(200 * 100, 0xFFFFFFFF), {200, 100});
  }
  void click(const elements::Window&, const behind::Place& at, input::Button, int) override {
    log_.add("behind click " + std::to_string(std::lround(at.x * 1000)) + " " +
             std::to_string(std::lround(at.y * 1000)));
  }
  void point(const elements::Window&, const behind::Place& at) override {
    log_.add("behind point " + std::to_string(std::lround(at.x * 1000)));
  }
  void drag(const elements::Window&, const behind::Place&, const behind::Place&) override {
    log_.add("behind drag");
  }
  void scroll(const elements::Window&, const behind::Place&, int, const int down) override {
    log_.add("behind scroll " + std::to_string(down));
  }
  void press(const elements::Window&, const std::vector<input::Key>& keys) override {
    log_.add("behind press " + std::to_string(keys.size()));
  }
  void write(const elements::Window&, const std::string& text) override {
    log_.add("behind write " + text);
  }
  void open(const std::string& app, const std::string& what) override {
    log_.add("open " + app + " " + what);
  }

private:
  Log& log_;
};

// A device whose person allows what a test wants.
struct Device {
  Log log;
  // What someone there does by themselves.
  std::atomic<net::Time> pressedAt{net::Clock::now() - 1h};
  std::atomic<std::uint32_t> pressedIn{1};
  std::atomic<int> width{640};
  app::NodeThread node;

  Device(const std::uint16_t port, const std::uint16_t others)
      : node{port,
             {.secret = net::makeKeyPair().secret, .name = "Laptop", .known = {}},
             {},
             {.onView = [](const auto&) {},
              .onPicture = [](const auto&, const auto&) {},
              .onCopied = [](const auto&) {},
              .onSettings = [](const auto&) {},
              .onTalk = [](const auto&, const auto&) {},
              .onNotice = [](const auto&) {},
              .portOfOthers = others,
              .session = [this] { return parts(); }}} {
    node.tell([](app::Node& each) {
      each.setScreens(
          {{.id = 7, .name = "Main", .pixels = {640, 360}, .place = {640, 360}},
           {.id = 8, .name = "Side", .pixels = {320, 180}, .left = 640, .place = {320, 180}}});
    });
  }
  session::Session::Parts parts() {
    const auto silence = [](const auto&) { return std::make_shared<int>(); };
    return {
        .wake = {},
        .onPicture = {},
        .take =
            [](const auto& wanted, const auto& onPicture) {
              const video::Size size =
                  wanted.screen == 7 ? video::Size{640, 360} : video::Size{320, 180};
              onPicture(video::fromPixels(
                  std::vector<std::uint32_t>(static_cast<std::size_t>(size.width * size.height),
                                             0xFF336699),
                  size));
              return std::make_shared<session::ScreenHost::Pictures>();
            },
        .makeInjector = [this] { return input::Injector{std::make_unique<Paper>(log)}; },
        .look = [] { return std::nullopt; },
        .whereIsPointer = [] { return std::nullopt; },
        .devices = {.system = silence, .microphone = silence, .speaker = silence, .voice = silence},
        .makeReader = [this] { return std::make_unique<Notes>(log); },
        .makeHands = [this] { return std::make_unique<NotesBehind>(log); },
        .lookForPerson =
            [this] {
              const auto since = std::chrono::duration_cast<std::chrono::milliseconds>(
                  net::Clock::now() - pressedAt.load());
              return desktop::LastInput{.sinceMove = 1h, .sincePress = since, .front = pressedIn};
            }};
  }
  void allow(const session::May& may) {
    node.tell([may](app::Node& each) {
      each.changeSettings([&](app::Settings& settings) {
        for (auto& known : settings.known) {
          known.may = may;
        }
      });
    });
  }
};

struct Pair {
  std::uint16_t port{static_cast<std::uint16_t>(20'000 + std::random_device{}() % 20'000)};
  std::uint16_t other{static_cast<std::uint16_t>(port + 1)};
  agent::Devices devices{
      {.port = port,
       .settings = {.secret = net::makeKeyPair().secret, .name = "Kap", .known = {}},
       .onSettings = [](const auto&) {},
       .portOfOthers = other,
       .usesRelay = false,
       .patience = 3s,
       .calm = 50ms,
       .idle = 100ms}};
  agent::Server server{devices, {"localhost:" + std::to_string(port)}};
  Device laptop{other, app::kPort};

  json ask(const std::string& method, const json& params) {
    const auto answer = server.handle(
        json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}}.dump());
    REQUIRE(answer);
    return json::parse(*answer);
  }
  json call(const std::string& tool, const json& given = json::object()) {
    return ask("tools/call", {{"name", tool}, {"arguments", given}})["result"];
  }
  static std::string textOf(const json& result) {
    return result["content"].back()["text"].get<std::string>();
  }
  bool eventually(const std::function<bool()>& happened) {
    for (const auto end = net::Clock::now() + 10s; net::Clock::now() < end;) {
      if (happened()) {
        return true;
      }
      std::this_thread::sleep_for(10ms);
    }
    return false;
  }
  void join() {
    const auto written = textOf(call("invite"));
    const auto start = written.find(session::kInvitationStart);
    REQUIRE(start != std::string::npos);
    const auto invitation =
        session::toInvitation(written.substr(start, written.find('\n', start) - start));
    REQUIRE(invitation);
    laptop.node.tell([invitation = *invitation](app::Node& node) { node.join(invitation); });
    REQUIRE(eventually(
        [&] { return textOf(call("devices")).find("\"online\":true") != std::string::npos; }));
  }
};

} // namespace

TEST_CASE("an agent finds out what it can do") {
  Pair pair;
  const auto start = pair.ask("initialize", {{"protocolVersion", "2025-03-26"}})["result"];
  CHECK(start["protocolVersion"] == "2025-03-26");
  CHECK(start["capabilities"].contains("tools"));
  CHECK(!pair.server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"));
  const auto tools = pair.ask("tools/list", json::object())["result"]["tools"];
  CHECK(tools.size() == 10);
  // Before 2026-07-28 both agreed on a version first, and since then each message has one.
  CHECK(pair.ask("initialize", {{"protocolVersion", "1999-01-01"}})["result"]["protocolVersion"] ==
        "2025-11-25");
  CHECK(pair.ask("server/discover", json::object())["result"]["supportedVersions"][0] ==
        "2026-07-28");
  const json other{{"_meta", {{"io.modelcontextprotocol/protocolVersion", "1999-01-01"}}}};
  CHECK(pair.ask("tools/list", other)["error"]["code"] == -32022);
  CHECK(pair.ask("nothing", json::object())["error"]["code"] == -32601);
  CHECK(json::parse(*pair.server.handle("not json"))["error"]["code"] == -32700);
  CHECK(pair.call("devices")["content"][0]["text"] ==
        "There are no devices yet. Use invite to add one.");
  CHECK(pair.call("click", {{"device", "Laptop"}})["isError"] == true);
}

TEST_CASE("an agent uses a device as far as the person there allows it") {
  Pair pair;
  pair.join();
  const json laptop{{"device", "laptop"}};

  auto refused = pair.call("look", laptop);
  CHECK(refused["isError"] == true);
  CHECK(Pair::textOf(refused).starts_with("The screen of Laptop cannot be used yet."));

  pair.laptop.allow({.mouse = false, .keys = false});
  const auto seen = pair.call("look", laptop);
  REQUIRE(!seen.contains("isError"));
  CHECK(seen["content"][0]["mimeType"] == "image/jpeg");
  CHECK(Pair::textOf(seen) == "640 x 360 pixels");
  refused = pair.call("click", {{"device", "laptop"}, {"x", 10}, {"y", 10}});
  CHECK(Pair::textOf(refused).starts_with("The mouse and the keyboard of Laptop"));

  pair.laptop.allow({});
  const auto works = [&](const std::string& tool, json given) {
    given["device"] = "laptop";
    return !pair.call(tool, given).contains("isError");
  };
  auto& log = pair.laptop.log;
  CHECK(works("click", {{"x", 320}, {"y", 180}, {"times", 2}}));
  CHECK(log.has("move 320 180"));
  CHECK(log.has("button 1 down 2"));
  CHECK(works("drag", {{"x", 0}, {"y", 0}, {"to_x", 639}, {"to_y", 359}}));
  CHECK(log.has("drag 639 359"));
  CHECK(works("scroll", {{"x", 1}, {"y", 1}, {"down", 3}}));
  CHECK(log.has("scroll 0 360"));
  CHECK(works("write", {{"text", "grüezi 你好\n"}}));
  CHECK(log.has("write grüezi 你好"));
  CHECK(log.has("key 40 down"));
  CHECK(works("press", {{"keys", "cmd+a"}}));
  CHECK(log.has("key 227 up"));

  CHECK(!works("click", {{"x", 640}, {"y", 1}}));
  CHECK(!works("press", {{"keys", "hello"}}));

  const auto side = pair.call("look", {{"device", "laptop"}, {"screen", 8}});
  CHECK(Pair::textOf(side) == "320 x 180 pixels");
  CHECK(works("click", {{"x", 0}, {"y", 0}}));
  CHECK(log.has("move 640 0"));
}

TEST_CASE("an agent knows how a device is before it uses it") {
  Pair pair;
  pair.join();
  const auto device = [&] { return json::parse(Pair::textOf(pair.call("devices")))[0]; };
  pair.laptop.node.tell([](app::Node& node) {
    node.setStatus({.system = "Test 1", .isLocked = true, .battery = 42}, true, false);
  });
  REQUIRE(pair.eventually([&] { return device().contains("system"); }));
  auto now = device();
  CHECK(now["online"] == true);
  CHECK(now["route"].is_string());
  CHECK(now["delay_ms"].is_number());
  CHECK(now["locked"] == true);
  CHECK(now["battery"] == "42%");
  CHECK(now["allows"]["screen"] == "ask");
  pair.laptop.allow({});
  CHECK(pair.eventually([&] { return device()["allows"]["screen"] == "yes"; }));
  CHECK(device()["allows"]["input"] == "blocked by its system");
}

TEST_CASE("nothing that an agent sends ends the program") {
  Pair pair;
  for (const auto* const message :
       {R"({"id":1,"method":5})", R"({"id":1,"method":"initialize","params":[]})",
        R"({"id":1,"method":"initialize","params":{"protocolVersion":7}})",
        R"({"id":1,"method":"tools/call","params":"x"})",
        R"({"id":1,"method":"tools/call","params":{"name":{},"arguments":3}})", "[]", "{}"}) {
    CAPTURE(message);
    CHECK_NOTHROW(static_cast<void>(pair.server.queueOf(message)));
    CHECK_NOTHROW(static_cast<void>(pair.server.handle(message)));
  }
  pair.join();
  pair.laptop.allow({});
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  for (const json& number : {json(1e300), json(-1e300), json(1ULL << 40), json("1")}) {
    CAPTURE(number);
    CHECK(pair.call("click", {{"device", "Laptop"}, {"x", number}, {"y", 1}})["isError"] == true);
  }
}

TEST_CASE("an agent knows its devices from the start") {
  app::Settings settings{.secret = net::makeKeyPair().secret, .name = "Kap", .known = {}};
  settings.known.push_back({.key = net::makeKeyPair().open, .name = "Laptop"});
  agent::Devices devices{
      {.settings = settings, .onSettings = [](const auto&) {}, .usesRelay = false}};
  CHECK(devices.list().size() == 1);
}

TEST_CASE("a device that was used can be removed") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  static_cast<void>(pair.call("forget", {{"device", "Laptop"}}));
  REQUIRE(pair.eventually([&] { return pair.devices.list().empty(); }));
  std::this_thread::sleep_for(200ms);
  CHECK_NOTHROW(pair.devices.stopIdle());
}

TEST_CASE("a picture counts for every way to call a device") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  const auto id = pair.devices.idFor("Laptop");
  CHECK(!pair.call("click", {{"device", id}, {"x", 1}, {"y", 1}}).contains("isError"));
  CHECK(!pair.call("click", {{"device", "LAPTOP"}, {"x", 1}, {"y", 1}}).contains("isError"));
}

TEST_CASE("the person at the device can end it") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  REQUIRE(!pair.call("look", {{"device", "laptop"}}).contains("isError"));
  pair.laptop.node.tell([](app::Node& node) { node.close(true); });
  CHECK(pair.eventually([&] {
    return Pair::textOf(pair.call("look", {{"device", "laptop"}})) ==
           "The person at Laptop did not allow it, or stopped it.";
  }));
}

TEST_CASE("several things are done at once, and only shown if something changed") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  const auto use = [&](const json& steps) {
    return pair.call("use", {{"device", "Laptop"}, {"steps", steps}});
  };
  auto& log = pair.laptop.log;
  const auto done = use({{{"click", {{"x", 5}, {"y", 6}}}},
                         {{"write", "hello"}},
                         {{"press", "enter"}},
                         {{"scroll", {{"x", 1}, {"y", 1}, {"down", 1}}}}});
  CHECK(done["content"].size() == 1);
  CHECK(Pair::textOf(done) == "Done. The screen looks the same as before.");
  CHECK(log.has("move 5 6"));
  CHECK(log.has("write hello"));
  CHECK(log.has("key 40 down"));
  CHECK(log.has("scroll 0 120"));

  const auto failed = use({{{"write", "again"}}, {{"click", {{"x", 5000}, {"y", 6}}}}});
  CHECK(failed["isError"] == true);
  CHECK(Pair::textOf(failed).starts_with("Step 2 did not work."));
  CHECK(pair.eventually([&] { return log.has("write again"); }));
  CHECK(use(json::array())["isError"] == true);
  CHECK(use({{{"dance", 1}}})["isError"] == true);
  CHECK(use({7})["isError"] == true);
}

TEST_CASE("an agent can read a window and use what is in it by number") {
  Pair pair;
  pair.join();
  CHECK(pair.call("read", {{"device", "Laptop"}})["isError"] == true);
  pair.laptop.allow({});
  const auto read = [&](json given) {
    given["device"] = "Laptop";
    return Pair::textOf(pair.call("read", given));
  };
  CHECK(read({}) == "5 Notes: All (in front)\n");
  const auto all = read({{"window", 5}});
  CHECK(all.starts_with("1 window All\n 2 field\n 3 button Add\n 10 row An old note\n"));
  CHECK(read({{"window", 5}}) == "Nothing changed in this window.");
  CHECK(read({{"window", 5}, {"all", true}}) == all);

  const auto use = [&](const json& steps, const bool withWindow = true) {
    json given{{"device", "Laptop"}, {"steps", steps}};
    if (withWindow) {
      given["window"] = 5;
    }
    return pair.call("use", given);
  };
  const json write{{"fill", {{"element", 2}, {"text", "Buy milk"}}}};
  CHECK(Pair::textOf(use(json::array({write}))) == "~ 2 field = Buy milk\n");
  CHECK(Pair::textOf(use({{{"click", {{"element", 3}}}}})) == "~ 2 field\n+ 100 row Buy milk\n");
  use({{{"click", {{"element", 3}, {"button", "right"}}}}});
  CHECK(pair.laptop.log.has("menu"));
  const auto opened = use({write, {{"click", {{"element", 3}}}}})["content"];
  REQUIRE(opened.size() == 3);
  CHECK(opened[1]["text"] == "New window: 6 Notes: Too many\n");
  CHECK(opened[2]["text"].get<std::string>().starts_with("1 window All\n"));
  CHECK(use(json::array({write}))["content"].size() == 1); // It knows that one now.

  const json other{{"fill", {{"element", 2}, {"text", "Eggs"}}}};
  const auto failed = use({other, {{"click", {{"element", 2}}}}});
  CHECK(failed["isError"] == true);
  CHECK(Pair::textOf(failed) == "Step 2 did not work. The app cannot do "
                                "this with it. Those before it were done.\n~ 2 field = Eggs\n");
  CHECK(use(json::array({write}), false)["isError"] == true);
  const auto closed = use({{{"click", {{"element", 10}}}}});
  CHECK(!closed.contains("isError"));
  CHECK(Pair::textOf(closed) == "Done. This window is closed now.");
  pair.laptop.allow({.mouse = false, .keys = false});
  CHECK(use(json::array({write}))["isError"] == true);
}

TEST_CASE("an agent uses a window behind others without the mouse of the person") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  auto& log = pair.laptop.log;
  const auto use = [&](const json& steps) {
    return pair.call("use", {{"device", "Laptop"}, {"window", 5}, {"steps", steps}});
  };
  const json click{{"click", {{"x", 100}, {"y", 50}}}};
  CHECK(use(json::array({click}))["isError"] == true); // In which picture?
  const auto seen = pair.call("look", {{"device", "Laptop"}, {"window", 5}});
  CHECK(seen["content"][0]["type"] == "image");
  CHECK(Pair::textOf(seen) == "window 5, 200 x 100 pixels");
  const auto done = use({click,
                         {{"scroll", {{"x", 1}, {"y", 1}, {"down", 2}}}},
                         {{"drag", {{"x", 1}, {"y", 1}, {"to_x", 9}, {"to_y", 9}}}},
                         {{"write", "hello"}},
                         {{"press", "cmd+a"}},
                         {{"front", json::object()}}});
  CHECK(!done.contains("isError"));
  CHECK(Pair::textOf(done) == "window 5, 200 x 100 pixels"); // After its text.
  for (const auto* const line : {"behind click 503 505", "behind scroll 240", "behind drag",
                                 "behind write hello", "behind press 2", "front"}) {
    CAPTURE(line);
    CHECK(log.has(line));
  }
  CHECK(!log.has("write hello"));
  // A new window has no number yet, so it lists them.
  const auto opened = pair.call(
      "use", {{"device", "Laptop"},
              {"steps", {{{"open", "Notes"}}, {{"open", {{"app", "Notes"}, {"what", "a.txt"}}}}}}});
  CHECK(Pair::textOf(opened) == "5 Notes: All (in front)\n");
  CHECK(log.has("open Notes "));
  CHECK(log.has("open Notes a.txt"));
  CHECK(use(json::array({{{"open", json::object()}}}))["isError"] == true);
  CHECK(!use(json::array({{{"move", {{"x", 100}, {"y", 1}}}}})).contains("isError"));
  CHECK(log.has("behind point 503"));
  CHECK(use(json::array({{{"click", {{"x", 200}, {"y", 1}}}}}))["isError"] == true);
  // The screen has a picture of its own.
  CHECK(pair.call("click", {{"device", "Laptop"}, {"x", 1}, {"y", 1}})["isError"] == true);
}

TEST_CASE("a person can take over what an agent uses, and give it back") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  auto& laptop = pair.laptop;
  const auto use = [&](const json& steps, const bool withWindow = true, const bool goOn = false) {
    json given{{"device", "Laptop"}, {"steps", steps}, {"go_on", goOn}};
    if (withWindow) {
      given["window"] = 5;
    }
    return pair.call("use", given);
  };
  const auto press = [&](const std::uint32_t window) {
    laptop.pressedIn = window;
    laptop.pressedAt = net::Clock::now();
  };
  const json write = json::array({{{"write", "one"}}});
  const json wait = json::array({{{"wait", {{"person", true}, {"seconds", 5}}}}});
  CHECK(!use(write).contains("isError"));
  press(1); // Somewhere else.
  std::this_thread::sleep_for(300ms);
  CHECK(!use(write).contains("isError"));

  press(5);
  std::this_thread::sleep_for(300ms);
  auto refused = use(json::array({{{"write", "two"}}}));
  CHECK(refused["isError"] == true);
  CHECK(Pair::textOf(refused).find("The person there took it over. Wait with") !=
        std::string::npos);
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError")); // It may still look.
  refused = use(json::array({{{"click", {{"x", 1}, {"y", 1}}}}}), false);
  CHECK(Pair::textOf(refused).find("took it over") != std::string::npos);
  CHECK(!laptop.log.has("behind write two"));

  SUBCASE("with the button") {
    std::thread later{[&] {
      std::this_thread::sleep_for(300ms);
      laptop.node.tell([](app::Node& node) {
        net::Key agent{};
        node.changeSettings(
            [&](const app::Settings& settings) { agent = settings.known.front().key; });
        node.yield(agent, false);
      });
    }};
    const auto waited = use(wait);
    later.join();
    CHECK(Pair::textOf(waited).find("did not happen in time") == std::string::npos);
  }
  SUBCASE("by telling the agent") {
    CHECK(!use(write, true, true).contains("isError"));
  }
  CHECK(!use(json::array({{{"write", "two"}}})).contains("isError"));
  CHECK(laptop.log.has("behind write two"));
}

TEST_CASE("an agent can wait for something in the middle of its steps") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  auto& log = pair.laptop.log;
  const auto use = [&](const json& steps) {
    return pair.call("use", {{"device", "Laptop"}, {"steps", steps}});
  };
  const json add{{"role", "button"}, {"name", "add"}};
  log.isLate = true;
  std::thread later{[&] {
    std::this_thread::sleep_for(200ms);
    log.isLate = false;
  }};
  // Without a window, because the element says where it is.
  auto done = use({{{"wait", {{"element", add}}}},
                   {{"write", {{"element", {{"role", "field"}}}, {"text", "Milk"}}}},
                   {{"click", {{"element", add}}}}});
  later.join();
  CHECK(!done.contains("isError"));
  CHECK(log.has("write Milk"));
  CHECK(Pair::textOf(done).find("row") != std::string::npos);

  const json never{{"wait", {{"element", {{"name", "Remove"}}}, {"seconds", 0}}}};
  done = use({never, {{"write", "not this"}}});
  CHECK(done["content"][0]["text"] ==
        "Step 1 waited, but it did not happen in time. Those after it were not done.\n");
  CHECK(!log.has("write not this"));
  CHECK(!use(json::array({{{"wait", {{"element", {{"name", "Remove"}}}, {"gone", true}}}}}))
             .contains("isError"));
  CHECK(use(json::array({{{"wait", {{"element", {{"role", "nonsense"}}}}}}}))["isError"] == true);
  CHECK(use(json::array({{{"wait", {{"element", json::object()}}}}}))["isError"] == true);

  // The picture of this device never changes.
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  const json part{{"x", 1}, {"y", 1}, {"width", 50}, {"height", 50}};
  done = use(json::array({{{"wait", {{"part", part}, {"seconds", 0}}}}}));
  CHECK(done["content"][0]["text"] == "Step 1 waited, but it did not happen in time.\n");
}

TEST_CASE("a secret gets into a password field, and never into an answer") {
  Pair pair;
  pair.join();
  pair.laptop.allow({.shell = true});
  auto& log = pair.laptop.log;
  log.hasPassword = true;
  const std::string secret = "hünter2\\\"x";
  agent::Server server{pair.devices,
                       {},
                       agent::Server::Ports::none,
                       [&](const std::string& name) {
                         if (name != "github" && name != "user") {
                           throw agent::Problem{"There is no such secret."};
                         }
                         return secret;
                       },
                       {"user"}};
  std::string answers;
  const auto call = [&](const std::string& tool, json given) {
    given["device"] = "Laptop";
    const json params{{"name", tool}, {"arguments", given}};
    const json message{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", params}};
    const auto result = json::parse(*server.handle(message.dump()))["result"];
    for (const auto& each : result["content"]) {
      answers += each.contains("text") ? each["text"].get<std::string>() : std::string{};
    }
    return result;
  };
  const auto put = [&](const std::string& name, const json& element) {
    return call("use",
                {{"window", 5}, {"steps", {{{"secret", {{"name", name}, {"element", element}}}}}}});
  };
  static_cast<void>(call("read", {{"window", 5}}));
  CHECK(!put("github", {{"role", "password"}}).contains("isError"));
  CHECK(log.has("password " + secret));
  CHECK(!call("look", {}).contains("isError"));

  CHECK(put("github", 2)["isError"] == true); // Everyone can read this one.
  CHECK(!log.has("write " + secret));
  CHECK(put("other", 4)["isError"] == true);
  CHECK(!put("user", 2).contains("isError")); // The owner allowed it.
  CHECK(log.has("write " + secret));

  log.showsPassword = true; // As the eye next to it does.
  CHECK(put("github", 4)["isError"] == true);
  CHECK(Pair::textOf(call("read", {{"window", 5}, {"all", true}})).find("field Password = •••") !=
        std::string::npos);
  const auto picture = call("look", {});
  CHECK(picture["isError"] == true);
  CHECK(picture["content"].size() == 1);
  CHECK(call("look", {{"part", {{"x", 1}, {"y", 1}}}})["isError"] == true);
#ifndef _WIN32 // Wine has no shell that works.
  CHECK(
      Pair::textOf(call("run", {{"command", "printf '%s' '" + secret + "'"}})).starts_with("•••"));
#endif
  log.showsPassword = false;
  CHECK(!call("look", {}).contains("isError"));
  CHECK(answers.find("nter2") == std::string::npos);
}

#ifndef _WIN32
TEST_CASE("a secret comes from a command, and only its name goes to it") {
  const auto get = agent::Secrets::from("printf '%s\\n'");
  CHECK(get("op://Personal/GitHub/password") == "op://Personal/GitHub/password");
  for (const auto* const name : {"", "-x", "a'; echo b; '", "$HOME", "`id`", "a\nb"}) {
    CAPTURE(name);
    CHECK_THROWS_AS(static_cast<void>(get(name)), agent::Problem);
  }
  try {
    static_cast<void>(agent::Secrets::from("echo half; false")("x"));
    FAIL("It did not work.");
  } catch (const agent::Problem& problem) {
    CHECK(std::string{problem.what()} == "The secret x could not be read.");
  }
}
#endif

TEST_CASE("a part of the screen can be looked at") {
  Pair pair;
  pair.join();
  pair.laptop.allow({});
  const auto look = [&](const json& part) {
    return pair.call("look", {{"device", "Laptop"}, {"part", part}});
  };
  CHECK(look({{"x", 1}, {"y", 1}})["isError"] == true); // Of which picture?
  REQUIRE(!pair.call("look", {{"device", "Laptop"}}).contains("isError"));
  const auto seen = look({{"x", 600}, {"y", 10}, {"width", 100}, {"height", 20}});
  CHECK(seen["content"].size() == 1);
  CHECK(seen["content"][0]["type"] == "image");
  // Places still are in the whole one.
  CHECK(!pair.call("click", {{"device", "Laptop"}, {"x", 639}, {"y", 1}}).contains("isError"));
}

TEST_CASE("a picture is the same unless someone would see a difference") {
  constexpr video::Size kSize{640, 360};
  std::vector<std::uint32_t> pixels(640 * 360, 0xFF808080);
  const auto before = video::fromPixels(pixels, kSize);
  for (std::size_t at = 0; at < pixels.size(); at += 2) {
    pixels[at] = 0xFF818181; // As after compressing it again.
  }
  CHECK(image::looksSame(before, video::fromPixels(pixels, kSize)));
  for (std::size_t row = 100; row < 110; ++row) { // A cursor.
    pixels[row * 640 + 300] = pixels[row * 640 + 301] = 0xFF000000;
  }
  CHECK(!image::looksSame(before, video::fromPixels(pixels, kSize)));
}

TEST_CASE("an agent reads what a terminal shows in the end") {
  using agent::toPlain;
  CHECK(toPlain("\x1B[1;31merror\x1B[0m: no\r\n") == "error: no\n");
  CHECK(toPlain("start\n 10%\r 50%\r100%\ndone") == "start\n100%\ndone");
  CHECK(toPlain(" 50%\r") == " 50%");
  CHECK(toPlain("\x1B]0;title\agrüezi\tyou\x1B]8;;x\x1B\\!") == "grüezi\tyou!");
  CHECK(toPlain("cut \x1B[3") == "cut ");
  CHECK(toPlain("\x1B") == "");

  // Letters are not cut in two, wherever a part ends.
  session::Order order{.id = {1}, .state = session::Order::State::running};
  for (int letter = 0; letter < 20'000; ++letter) {
    order.output += "ü";
  }
  order.output.insert(0, "x");
  std::string all;
  for (std::uint64_t from = 0; from < order.output.size();) {
    const auto text = agent::describe(order, from);
    all += text.substr(0, text.find('\n'));
    from = std::stoull(text.substr(text.find("from: ") + 6));
  }
  CHECK(all == order.output);
}

TEST_CASE("large pictures get smaller, and small ones stay") {
  const auto make = [](const int width, const int height) {
    return video::fromPixels(
        std::vector<std::uint32_t>(static_cast<std::size_t>(width * height), 0xFF0000FF),
        {width, height});
  };
  // As https://platform.claude.com/docs/en/build-with-claude/vision says.
  CHECK(image::toImage(make(1920, 1080)).size == video::Size{1456, 819});
  CHECK(image::sizeFor({1000, 1000}) == video::Size{1000, 1000});
  CHECK(image::toImage(make(300, 200)).size == video::Size{300, 200});
  CHECK(image::toBase64("Man") == "TWFu");
  CHECK(image::toBase64("Ma") == "TWE=");
  CHECK(image::toBase64("M") == "TQ==");
}

TEST_CASE("an agent lets another one use a device") {
  Pair pair;
  const auto join = [&](agent::Server& with) {
    const auto text = Pair::textOf(json::parse(*with.handle(
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"invite"}})"))["result"]);
    const auto at = text.find(session::kInvitationStart);
    return text.substr(at, text.find_first_of(" \n", at) - at);
  };
  const auto invitation = session::toInvitation(join(pair.server));
  REQUIRE(invitation);
  pair.laptop.node.tell([&](app::Node& node) { node.join(*invitation); });
  const auto isOnline = [&](agent::Devices& devices) {
    return std::ranges::any_of(
        devices.list(), [](const auto& each) { return each.stage == app::Stage::connected; });
  };
  const auto eventually = [](const auto& happened) {
    const auto end = net::Clock::now() + 5s;
    while (!happened() && net::Clock::now() < end) {
      std::this_thread::sleep_for(10ms);
    }
    return happened();
  };
  REQUIRE(eventually([&] { return isOnline(pair.devices); }));
  pair.laptop.node.tell([](app::Node& node) { node.setStatus({.system = "Test 1"}, true, true); });
  pair.laptop.allow({.share = true});
  REQUIRE(eventually([&] {
    return Pair::textOf(pair.call("devices")).find(R"("share":"yes")") != std::string::npos;
  }));

  const auto port = static_cast<std::uint16_t>(pair.port + 2);
  agent::Devices friends{{.port = port,
                          .settings = {.secret = net::makeKeyPair().secret, .name = "Friend"},
                          .onSettings = [](const auto&) {},
                          .portOfOthers = pair.other,
                          .usesRelay = false,
                          .patience = 3s,
                          .calm = 50ms}};
  agent::Server server{friends, {"localhost:" + std::to_string(port)}};
  CHECK(pair.call("share", {{"device", "Laptop"}, {"invitation", "nonsense"}})["isError"] == true);
  const auto shared =
      pair.call("share", {{"device", "Laptop"}, {"invitation", join(server)}, {"input", false}});
  CHECK(!shared.contains("isError"));
  CHECK(eventually([&] { return isOnline(friends); }));
}

#ifndef _WIN32 // Wine has no shell that works.
TEST_CASE("an agent runs commands on a device") {
  Pair pair;
  pair.join();
  const auto status = [&](const json& result) { return Pair::textOf(result); };
  const auto idIn = [](const std::string& text) {
    const auto start = text.find("id: ") + 4;
    return text.substr(start, text.find(',', start) - start);
  };
  auto waiting = pair.call("run", {{"device", "Laptop"}, {"command", "echo hello; exit 3"}});
  CHECK(status(waiting).starts_with("Waiting."));
  const auto text = status(waiting);
  const auto id = idIn(text);
  pair.laptop.allow({.shell = true});
  const auto after = pair.call("run", {{"device", "Laptop"}, {"id", id}});
  CHECK(status(after).starts_with("hello\nExit code 3."));
  CHECK(status(after).find("id: ") == std::string::npos);

  // Sending it again finds the first one.
  const auto mark = std::filesystem::temp_directory_path() / "kapc-agent-test";
  std::filesystem::remove(mark);
  const json twice{{"device", "Laptop"},
                   {"id", "0123456789abcdef0123456789abcdef"},
                   {"command", "echo ran >> " + mark.string()}};
  CHECK(status(pair.call("run", twice)).starts_with("Exit code 0."));
  CHECK(status(pair.call("run", twice)).starts_with("Exit code 0."));
  CHECK(std::filesystem::file_size(mark) == 4);
  std::filesystem::remove(mark);

  const auto slow =
      status(pair.call("run", {{"device", "Laptop"}, {"command", "sleep 60"}, {"wait", 1}}));
  CHECK(slow.starts_with("Still running."));
  const json again{{"device", "Laptop"}, {"id", idIn(slow)}};
  static_cast<void>(pair.call("end_command", again));
  CHECK(status(pair.call("run", again)).starts_with("Stopped."));

  const auto large = pair.call(
      "run", {{"device", "Laptop"}, {"command", "head -c 300000 /dev/zero | tr '\\0' x"}});
  CHECK(status(large).size() < 17'000);
  CHECK(status(large).find("284000 bytes left out, from 8000") != std::string::npos);
  CHECK(status(large).ends_with(", from: 300000"));
}
#endif

TEST_CASE("a port on a device leads to a program here") {
  using What = net::Loopback::Event::What;
  Pair pair;
  pair.join();
  agent::Server server{pair.devices, {}, agent::Server::Ports::given};
  const auto call = [&](const std::string& tool, const json& given) {
    const json params{{"name", tool}, {"arguments", given}};
    const json message{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", params}};
    return json::parse(*server.handle(message.dump()))["result"];
  };
  const auto change = [&](const std::vector<std::uint16_t>& ports) {
    pair.laptop.node.tell([ports](app::Node& node) {
      node.changeSettings([&](app::Settings& settings) { settings.known.front().ports = ports; });
    });
  };
  const auto eventually = [](const auto& happened) {
    const auto end = net::Clock::now() + 5s;
    while (!happened() && net::Clock::now() < end) {
      std::this_thread::sleep_for(5ms);
    }
    return happened();
  };

  // Answers everyone with a lot, and then ends.
  constexpr std::size_t kAnswer = 3'000'000;
  net::Loopback program{[] {}};
  const auto target = static_cast<std::uint16_t>(pair.port + 10);
  const auto there = static_cast<std::uint16_t>(pair.port + 11);
  REQUIRE(program.listen(target));
  // How much a program on the device gets when it asks.
  const auto ask = [&] {
    net::Loopback browser{[] {}};
    browser.connect(1, there);
    browser.mayRead(1, 2 * kAnswer);
    browser.write(1, net::Bytes(5));
    std::size_t got = 0;
    bool isGone = false;
    static_cast<void>(eventually([&] {
      for (const auto& event : program.takeEvents()) {
        if (event.what == What::came) {
          program.mayRead(event.id, 100);
        } else if (event.what == What::arrived) {
          program.write(event.id, net::Bytes(kAnswer));
          program.end(event.id);
        }
      }
      for (const auto& event : browser.takeEvents()) {
        got += event.data.size();
        isGone = isGone || event.what == What::gone || event.what == What::ended;
      }
      return isGone;
    }));
    return got;
  };

  json wish{{"device", "Laptop"}, {"port", 3000}, {"port_there", there}, {"what", "your shop"}};
  CHECK(call("open_port", wish)["isError"] == true); // Nobody said where to.
  wish["target"] = target;
  CHECK(pair.call("open_port", wish)["isError"] == true); // This one never may.
  CHECK(Pair::textOf(call("open_port", wish)).starts_with("Waiting."));
  CHECK(ask() == 0);
  change({there});
  CHECK(eventually([&] { return ask() == kAnswer; }));
  CHECK(Pair::textOf(call("open_port", wish)).starts_with("Open."));

  SUBCASE("until the agent closes it") {
    static_cast<void>(call("close_port", {{"device", "Laptop"}, {"port_there", there}}));
  }
  SUBCASE("until someone there takes it back") {
    change({});
  }
  SUBCASE("until someone there presses the keys") {
    pair.laptop.node.tell([](app::Node& node) { node.close(true); });
  }
  CHECK(eventually([&] { return ask() == 0; }));
}

TEST_CASE("calls do not wait for each other, except in the same queue") {
  std::mutex mutex;
  std::vector<std::string> done;
  std::atomic<bool> mayGoOn{};
  {
    agent::Calls calls{[&](const std::string& message) {
      while (message.starts_with("slow") && !mayGoOn) {
        std::this_thread::sleep_for(1ms);
      }
      const std::scoped_lock lock{mutex};
      done.push_back(message);
    }};
    const auto count = [&] {
      const std::scoped_lock lock{mutex};
      return done.size();
    };
    calls.add("slow command");
    calls.add("slow click", "laptop");
    calls.add("write", "laptop");
    calls.add("press", "laptop");
    calls.add("look", "desk");
    calls.add("devices");
    const auto end = net::Clock::now() + 5s;
    while (count() < 2 && net::Clock::now() < end) {
      std::this_thread::sleep_for(1ms);
    }
    CHECK(count() == 2); // Only those that nothing holds up.
    mayGoOn = true;
  }
  REQUIRE(done.size() == 6); // It waited for all of them.
  const auto at = [&](const char* const what) { return std::ranges::find(done, what); };
  CHECK(at("slow click") < at("write"));
  CHECK(at("write") < at("press"));
}

TEST_CASE("only what happens on a screen has a queue, whatever the device is called") {
  Pair pair;
  pair.join();
  const auto queue = [&](const std::string& tool, const std::string& device) {
    return pair.server.queueOf(
        json{{"id", 1},
             {"method", "tools/call"},
             {"params", {{"name", tool}, {"arguments", {{"device", device}}}}}}
            .dump());
  };
  const auto id = queue("click", "Laptop");
  CHECK(!id.empty());
  CHECK(queue("write", id) == id);
  CHECK(queue("run", "Laptop").empty());
  CHECK(queue("stop", "Laptop").empty());
  CHECK(queue("click", "nobody").empty());
  CHECK(pair.server.queueOf("not json").empty());
  CHECK(pair.server.queueOf(R"({"id":1,"method":"ping"})").empty());
}
