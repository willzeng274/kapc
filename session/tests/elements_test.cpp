#include "connected.hpp"

#include <session/elements_guest.hpp>
#include <session/elements_host.hpp>

#include <input/native.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <thread>
#include <variant>

using namespace std::chrono_literals;
using elements::Act;
using elements::Role;
using session::ElementsGuest;

namespace {

// A window with a field and a button.
class Form final : public elements::Reader {
public:
  struct State {
    std::mutex mutex;
    std::string done;
    std::atomic<bool> hangs{};
    // For the field.
    std::string text{"Zoë 你好"};
    Role role{Role::field};
    std::string owner{"field"};        // What has the keyboard.
    std::size_t stolenAfter{SIZE_MAX}; // Letters.
    std::size_t readableAfter{SIZE_MAX};
    std::size_t most{SIZE_MAX}; // Fit into it.
    std::string elsewhere;      // What was typed there.
    bool canFill{};
    bool hasButton{true};
    bool isWhole{};
    int reads{};
    int changes{}; // How many times it still looks different.
  };
  explicit Form(std::shared_ptr<State> state) : kept_{std::move(state)}, state_{*kept_} {}

  std::vector<elements::Window> windows() override {
    return {{.id = 7, .app = "Büro", .title = "Form", .place = {-5, 10, 300, 200}, .isFront = true},
            {.id = 8, .app = "Other", .title = "", .place = {}}};
  }
  elements::Tree read(const std::uint32_t window) override {
    while (state_.hangs) {
      std::this_thread::sleep_for(1ms);
    }
    if (window != 7) {
      throw elements::Problem{"there is no such window any more"};
    }
    const std::scoped_lock lock{state_.mutex};
    ++state_.reads;
    if (state_.changes > 0) {
      --state_.changes;
    }
    elements::Tree tree{.elements = {{.id = 1,
                                      .role = Role::window,
                                      .name = "Form " + std::to_string(state_.changes)},
                                     {.id = 2,
                                      .parent = 1,
                                      .role = Role::field,
                                      .name = "Name",
                                      .value = "Zoë 你好",
                                      .place = {1, 2, 3, 4},
                                      .isFocused = true,
                                      .canFill = true},
                                     {.id = 3,
                                      .parent = 1,
                                      .role = Role::button,
                                      .name = "Send",
                                      .isEnabled = false,
                                      .isSelected = true,
                                      .canPress = true}},
                        .isWhole = state_.isWhole};
    if (state_.hasButton) {
      tree.elements.push_back({.id = 4, .parent = 1, .role = Role::button, .name = "Use Passkey"});
      tree.elements.push_back({.id = 5, .parent = 1, .role = Role::button, .name = "Use"});
    }
    return tree;
  }
  void act(const std::uint32_t window, const std::uint32_t element, const Act act,
           const std::string& text) override {
    const std::scoped_lock lock{state_.mutex};
    if (act == Act::focus) {
      state_.owner = "field";
      return;
    }
    if (state_.role == Role::password) {
      if (!state_.canFill) {
        throw elements::Problem{"the app cannot do this with it"};
      }
      state_.text = text;
    }
    state_.done = std::to_string(window) + " " + std::to_string(element) + " " +
                  std::to_string(static_cast<int>(act)) + " " + text;
  }
  Field field(std::uint32_t, std::uint32_t) override {
    const std::scoped_lock lock{state_.mutex};
    return {.role = state_.role,
            .hasKeyboard = state_.owner == "field",
            .letters = lettersIn(state_.text)};
  }
  void bringToFront(std::uint32_t) override {
    const std::scoped_lock lock{state_.mutex};
    state_.done = "front";
  }
  std::string keyboardOwner() override {
    const std::scoped_lock lock{state_.mutex};
    return state_.owner;
  }
  static std::size_t lettersIn(const std::string& text) {
    return static_cast<std::size_t>(std::ranges::count_if(
        text, [](const char each) { return (static_cast<unsigned char>(each) & 0xC0) != 0x80; }));
  }

private:
  // The thread that reads can take longer than a test.
  std::shared_ptr<State> kept_;
  State& state_;
};

// Types into whatever has the keyboard.
class Keys final : public input::Injector::Native {
public:
  explicit Keys(std::shared_ptr<Form::State> state) : kept_{std::move(state)}, state_{*kept_} {}
  void move(double, double, const std::set<input::Button>&) override {}
  void moveBy(int, int, const std::set<input::Button>&) override {}
  void button(input::Button, bool, int) override {}
  void scroll(int, int, bool) override {}
  void key(int, input::Key, bool, bool) override {}
  void write(const std::string& text) override {
    const std::scoped_lock lock{state_.mutex};
    auto& where = state_.owner == "field" ? state_.text : state_.elsewhere;
    if (where.size() < state_.most) {
      where += text;
    }
    const auto letters = Form::lettersIn(state_.text);
    if (letters >= state_.stolenAfter) {
      state_.owner = "field Search in 1Password";
    }
    if (letters >= state_.readableAfter) {
      state_.role = Role::field;
    }
  }

private:
  std::shared_ptr<Form::State> kept_;
  Form::State& state_;
};

// Writes down what it is told to do.
class PaperHands final : public behind::Hands {
public:
  explicit PaperHands(std::shared_ptr<Form::State> state)
      : kept_{std::move(state)}, state_{*kept_} {}
  video::Picture picture(const elements::Window& window) override {
    if (window.id != 7) {
      throw elements::Problem{"there is no picture of this window"};
    }
    return video::fromPixels(std::vector<std::uint32_t>(60 * 40, 0xFF336699), {60, 40});
  }
  void click(const elements::Window&, const behind::Place& at, const input::Button button,
             const int times) override {
    note("click " + toText(at) + " " + std::to_string(static_cast<int>(button)) + " " +
         std::to_string(times));
  }
  void drag(const elements::Window&, const behind::Place& from, const behind::Place& to) override {
    note("drag " + toText(from) + " " + toText(to));
  }
  void scroll(const elements::Window&, const behind::Place& at, const int right,
              const int down) override {
    note("scroll " + toText(at) + " " + std::to_string(right) + " " + std::to_string(down));
  }
  void point(const elements::Window&, const behind::Place& at) override {
    note("point " + toText(at));
  }
  void press(const elements::Window&, const std::vector<input::Key>& keys) override {
    note("press " + std::to_string(keys.size()) + " " + std::to_string(keys.back() & 0xFF));
  }
  void write(const elements::Window&, const std::string& text) override { note("write " + text); }
  void open(const std::string& app, const std::string& what) override {
    note("open " + app + " " + what);
  }

private:
  static std::string toText(const behind::Place& at) {
    return std::to_string(std::lround(at.x * 100)) + "," + std::to_string(std::lround(at.y * 100));
  }
  void note(const std::string& what) {
    const std::scoped_lock lock{state_.mutex};
    state_.done = what;
  }
  std::shared_ptr<Form::State> kept_;
  Form::State& state_;
};

// Side a has the window, and side b wants to know what is in it.
struct Asking {
  Connected both;
  std::shared_ptr<Form::State> kept{std::make_shared<Form::State>()};
  Form::State& form{*kept};
  ElementsGuest guest;
  std::vector<ElementsGuest::Answer> answers;
  std::optional<session::ElementsHost> host;

  Asking() {
    host.emplace([this] { both.a.endpoint.wake(); },
                 [kept = kept] { return std::make_unique<Form>(kept); },
                 [kept = kept] { return input::Injector{std::make_unique<Keys>(kept)}; },
                 [kept = kept] { return std::make_unique<PaperHands>(kept); });
    host->allow(true, true);
    both.a.onMessage = [this](const auto& received) {
      CHECK(host->on(received.message, both.a.link()));
    };
    both.a.update = [this](net::Time) {
      host->update(both.a.link());
      return net::Time::max();
    };
    both.b.onMessage = [this](const auto& received) {
      auto answer = ElementsGuest::on(received.message);
      REQUIRE(answer);
      answers.push_back(std::move(*answer));
    };
  }
  // The answer to that question.
  ElementsGuest::Content wait(const std::uint32_t number) {
    REQUIRE(both.runUntil([&] { return !answers.empty() && answers.back().number == number; }));
    return answers.back().content;
  }
  std::string whyNot(const std::uint32_t number) {
    return std::get<session::Outcome>(wait(number)).why;
  }
};

} // namespace

TEST_CASE("another computer learns what is in the windows, as it is") {
  Asking test;
  auto& link = test.both.b.link();
  const auto windows =
      std::get<std::vector<elements::Window>>(test.wait(test.guest.askWindows(link)));
  Form same{test.kept};
  CHECK(windows == same.windows());
  const auto tree = std::get<elements::Tree>(test.wait(test.guest.askElements(7, 0ms, 0ms, link)));
  CHECK(tree.elements == same.read(7).elements);
  CHECK(!tree.isWhole);
  CHECK(test.whyNot(test.guest.askElements(9, 0ms, 0ms, link)) ==
        "there is no such window any more");
}

TEST_CASE("and can use it, as far as it may") {
  Asking test;
  auto& link = test.both.b.link();
  CHECK(test.whyNot(test.guest.act(7, 2, Act::fill, "ü", link)).empty());
  CHECK(test.form.done == "7 2 4 ü");
  test.host->allow(true, false);
  CHECK(!test.whyNot(test.guest.act(7, 3, Act::press, "", link)).empty());
  CHECK(test.form.done == "7 2 4 ü");
  test.host->allow(false, true);
  CHECK(!test.whyNot(test.guest.askWindows(link)).empty());
  CHECK(!test.whyNot(test.guest.act(7, 3, Act::press, "", link)).empty());
}

TEST_CASE("nothing is done with what is gone, or is covered") {
  Asking test;
  auto& link = test.both.b.link();
  test.form.isWhole = true;
  CHECK(test.whyNot(test.guest.act(7, 4, Act::press, "", link)).empty());
  CHECK(test.form.done == "7 4 1 ");
  test.form.done.clear();
  test.form.hasButton = false;
  CHECK(!test.whyNot(test.guest.act(7, 4, Act::press, "", link)).empty());
  CHECK(test.form.done.empty());
}

TEST_CASE("a window behind others can be seen and used, and only that") {
  Asking test;
  auto& link = test.both.b.link();
  const auto picture = std::get<image::Image>(test.wait(test.guest.askPicture(7, link)));
  CHECK(picture.size == video::Size{60, 40});
  CHECK(picture.jpeg.starts_with("\xFF\xD8"));
  CHECK(test.whyNot(test.guest.askPicture(8, link)) == "there is no picture of this window");
  const auto use = [&](const ElementsGuest::Use& what) {
    CHECK(test.whyNot(test.guest.use(7, what, link)).empty());
    return test.form.done;
  };
  CHECK(use(ElementsGuest::Click{.at = {0.5, 1}, .button = input::Button::right, .times = 2}) ==
        "click 50,100 2 2");
  CHECK(use(ElementsGuest::Point{{0.5, 0.25}}) == "point 50,25");
  CHECK(use(ElementsGuest::Drag{.from = {0, 0.1}, .to = {2, -1}}) == "drag 0,10 100,0");
  CHECK(use(ElementsGuest::Scrolling{.at = {0.2, 0.2}, .right = -5, .down = 240}) ==
        "scroll 20,20 -5 240");
  CHECK(use(ElementsGuest::Keys{0x700E3, 0x70004}) == "press 2 4");
  CHECK(use(std::string{"grüezi"}) == "write grüezi");
  CHECK(use(ElementsGuest::ToFront{}) == "front");
  CHECK(use(ElementsGuest::Open{.app = "Büro", .what = "https://kapc.awz.run"}) ==
        "open Büro https://kapc.awz.run");

  test.form.done.clear();
  test.host->allow(true, false);
  CHECK(!test.whyNot(test.guest.use(7, std::string{"no"}, link)).empty());
  CHECK(test.form.done.empty());
  test.host->allow(false, false);
  CHECK(!test.whyNot(test.guest.askPicture(7, link)).empty());
}

TEST_CASE("an app that hangs holds up nobody") {
  Asking test;
  test.form.hangs = true;
  test.guest.askElements(7, 0ms, 0ms, test.both.b.link());
  test.both.runFor(100ms);
  const auto start = net::Clock::now();
  test.host.reset();
  CHECK(net::Clock::now() - start < 1s);
  test.form.hangs = false;
  std::this_thread::sleep_for(50ms); // So that the form is not gone before the thread.
}

TEST_CASE("a window is read once nothing changes in it any more, or after a while") {
  Asking test;
  auto& link = test.both.b.link();
  test.form.changes = 4;
  const auto first = [&](const std::uint32_t number) {
    return std::get<elements::Tree>(test.wait(number)).elements.front().name;
  };
  CHECK(first(test.guest.askElements(7, 120ms, 5s, link)) == "Form 0");
  test.form.changes = 1000;
  const auto start = net::Clock::now();
  CHECK(first(test.guest.askElements(7, 120ms, 300ms, link)) != "Form 0");
  CHECK(net::Clock::now() - start < 2s);
}

TEST_CASE("someone can wait until something is there, or is gone") {
  Asking test;
  auto& link = test.both.b.link();
  const auto await = [&](const ElementsGuest::Wanted& wanted) {
    return std::get<ElementsGuest::Awaited>(test.wait(test.guest.await(wanted, link)));
  };
  // Large and small letters are the same, and without a window it is one of the app in front.
  auto now = await({.role = Role::button, .name = "use pass", .most = 1s});
  CHECK(now.happened);
  CHECK(now.window == 7);
  CHECK(now.element == 4);
  CHECK(await({.app = "büro", .name = "passkey", .most = 1s}).happened);
  CHECK(await({.name = "use", .most = 1s}).element == 5); // Better than only a part of it.
  CHECK(!await({.app = "nobody", .name = "passkey", .most = 60ms}).happened);
  CHECK(!await({.window = 7, .role = Role::link, .name = "passkey", .most = 60ms}).happened);
  CHECK(!await({.window = 7, .name = "Send", .most = 60ms}).happened); // Nobody can press it yet.
  CHECK(await({.window = 9, .name = "passkey", .isGone = true, .most = 1s}).happened);

  const auto start = net::Clock::now();
  CHECK(await({.window = 7, .name = "passkey", .steady = 200ms, .most = 5s}).happened);
  CHECK(net::Clock::now() - start >= 200ms);

  // Others get their answer while one waits.
  const auto waiting =
      test.guest.await({.window = 7, .name = "passkey", .isGone = true, .most = 5s}, link);
  CHECK(!std::get<std::vector<elements::Window>>(test.wait(test.guest.askWindows(link))).empty());
  {
    const std::scoped_lock lock{test.form.mutex};
    test.form.hasButton = false;
  }
  now = std::get<ElementsGuest::Awaited>(test.wait(waiting));
  CHECK(now.happened);
  CHECK(now.element == 0);

  // It learns nothing more once that is taken back.
  const auto late =
      test.guest.await({.window = 7, .name = "never there", .isGone = false, .most = 5s}, link);
  CHECK(!std::get<std::vector<elements::Window>>(test.wait(test.guest.askWindows(link))).empty());
  test.host->allow(false, false);
  CHECK(!test.whyNot(late).empty());
}

TEST_CASE("what someone types only goes where it should") {
  Asking test;
  auto& link = test.both.b.link();
  auto& form = test.form;
  form.text.clear();
  const auto type = [&](const std::string& text, const bool isSecret) {
    return test.whyNot(test.guest.type(7, 2, text, isSecret, link));
  };
  SUBCASE("into a field that did not have the keyboard before") {
    form.owner = "window Mail";
    CHECK(type("grüezi 你好, this is longer than what is typed at once", false).empty());
    CHECK(form.text == "grüezi 你好, this is longer than what is typed at once");
  }
  SUBCASE("and stops when something takes the keyboard") {
    form.stolenAfter = 1;
    const auto why = type("one two three four five six seven", false);
    CHECK(why.find("field Search in 1Password") != std::string::npos);
    CHECK(form.elsewhere.empty());
  }
  SUBCASE("also if the field is full") {
    form.most = 20;
    CHECK(type("one two three four five six seven eight nine", false).empty());
    CHECK(form.text == "one two three four f");
    form.role = Role::password;
    form.text.clear();
    form.most = 3;
    CHECK(type("hunter2", true) == "the field did not take letter 4");
  }
  SUBCASE("a secret straight into a password field") {
    form.role = Role::password;
    form.canFill = true;
    form.text = "old";
    CHECK(type("hünter2", true).empty());
    CHECK(form.text == "hünter2");
  }
  SUBCASE("a secret letter by letter if there is no other way") {
    form.role = Role::password;
    CHECK(type("hünter2", true).empty());
    CHECK(form.text == "hünter2");
  }
  SUBCASE("a secret stops with the letter after which something took the keyboard") {
    form.role = Role::password;
    form.stolenAfter = 3;
    const auto why = type("hünter2", true);
    CHECK(why.find("after letter 3") != std::string::npos);
    CHECK(why.find("hün") == std::string::npos);
    CHECK(form.elsewhere.empty());
  }
  SUBCASE("no secret where everyone can read it") {
    CHECK(type("hünter2", true).find("no password field") != std::string::npos);
    CHECK(form.text.empty());
  }
  SUBCASE("a secret stops once everyone can read it") {
    form.role = Role::password;
    form.readableAfter = 2;
    CHECK(type("hünter2", true).find("no password field") != std::string::npos);
    CHECK(form.text == "hü");
  }
  CHECK(form.elsewhere.empty());
}
