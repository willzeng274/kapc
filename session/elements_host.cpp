#include <session/elements_host.hpp>

#include <image/image.hpp>
#include <input/key_guard.hpp>
#include <journal/guard.hpp>

#include "send.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace session {
namespace {

constexpr std::size_t kLongestWhy = 500; // Some sentences.
constexpr double kWhole = 65536;         // As places are sent.
// More than that only comes from someone who does not wait for answers.
constexpr std::size_t kMostWaiting = 32;

net::Bytes toBytes(const auto& message) {
  net::Bytes bytes;
  if (!kapb::encode(message, bytes)) {
    bytes.clear();
  }
  return bytes;
}

net::Bytes toBytes(const std::uint32_t number, const std::vector<elements::Window>& windows) {
  std::vector<WindowAt> all;
  std::string texts;
  for (const auto& each : windows) {
    all.push_back({.id = each.id,
                   .left = each.place.left,
                   .top = each.place.top,
                   .width = static_cast<std::uint32_t>(each.place.width),
                   .height = static_cast<std::uint32_t>(each.place.height),
                   .app = static_cast<std::uint32_t>(each.app.size()),
                   .title = static_cast<std::uint32_t>(each.title.size()),
                   .front = static_cast<std::uint8_t>(each.isFront)});
    texts += each.app + each.title;
  }
  return toBytes(Windows{.number = number, .windows = all, .texts = texts});
}

std::uint8_t flagsOf(const elements::Element& element) {
  return static_cast<std::uint8_t>((element.isEnabled ? 1U : 0U) | (element.isFocused ? 2U : 0U) |
                                   (element.isSelected ? 4U : 0U) | (element.canPress ? 8U : 0U) |
                                   (element.canFill ? 16U : 0U));
}

net::Bytes toBytes(const std::uint32_t number, const elements::Tree& tree) {
  std::vector<ElementAt> all;
  std::string texts;
  for (const auto& each : tree.elements) {
    all.push_back({.id = each.id,
                   .parent = each.parent,
                   .left = each.place.left,
                   .top = each.place.top,
                   .width = static_cast<std::uint32_t>(each.place.width),
                   .height = static_cast<std::uint32_t>(each.place.height),
                   .name = static_cast<std::uint32_t>(each.name.size()),
                   .value = static_cast<std::uint32_t>(each.value.size()),
                   .role = static_cast<std::uint8_t>(each.role),
                   .flags = flagsOf(each)});
    texts += each.name + each.value;
  }
  return toBytes(
      Elements{.number = number, .whole = tree.isWhole, .elements = all, .texts = texts});
}

net::Bytes sorry(const std::uint32_t number, const std::string_view why) {
  return toBytes(Acted{.number = number, .why = why.substr(0, kLongestWhy)});
}

// Remembers what it read, to know later where that is.
class Memory {
public:
  explicit Memory(elements::Reader& reader) : reader_{reader} {}
  [[nodiscard]] elements::Reader& reader() const { return reader_; }

  std::vector<elements::Window> windows() {
    windows_ = reader_.windows();
    return windows_;
  }
  elements::Tree read(const std::uint32_t window) {
    auto tree = reader_.read(window);
    auto& places = places_[window];
    places.clear();
    for (const auto& element : tree.elements) {
      places[element.id] = element.place;
    }
    return tree;
  }
  // The window as it was a moment ago. Nothing if there is none.
  std::optional<elements::Window> find(const std::uint32_t window) {
    const auto known = [&] { return std::ranges::find(windows_, window, &elements::Window::id); };
    if (known() == windows_.end() || net::Clock::now() - at_ > std::chrono::seconds{2}) {
      at_ = net::Clock::now();
      windows();
    }
    return known() == windows_.end() ? std::nullopt : std::optional{*known()};
  }
  // Systems still press a button that something covers since it was read, or that a page replaced.
  void check(const std::uint32_t window, const std::uint32_t element) {
    if (read(window).isWhole && !placeOf(window, element)) {
      throw elements::Problem{"it is gone, or something covers it now, so nothing was done"};
    }
  }
  std::optional<elements::Place> placeOf(const std::uint32_t window, const std::uint32_t element) {
    const auto& places = places_[window];
    const auto place = places.find(element);
    return place == places.end() ? std::nullopt : std::optional{place->second};
  }

private:
  elements::Reader& reader_;
  std::vector<elements::Window> windows_;
  net::Time at_{};
  std::map<std::uint32_t, std::map<std::uint32_t, elements::Place>> places_;
};

// Until something is there, or is gone.
class Awaiting {
public:
  explicit Awaiting(const AwaitElement& wanted)
      : number_{wanted.number}, window_{wanted.window}, role_{wanted.role}, isGone_{wanted.gone},
        steady_{wanted.steady}, until_{net::Clock::now() + std::chrono::milliseconds{wanted.most}},
        app_{lower(wanted.app)}, name_{lower(wanted.name)} {}

  std::optional<net::Bytes> look(Memory& memory) {
    const auto found = find(memory);
    const auto now = net::Clock::now();
    const bool isSo = found.has_value() != isGone_;
    if (!isSo || found != last_) {
      since_ = now;
      last_ = found;
    }
    const bool happened = isSo && now - since_ >= steady_;
    if (!happened && now < until_) {
      return std::nullopt;
    }
    const auto [window, element] = found.value_or(Place{});
    return toBytes(
        Awaited{.number = number_, .happened = happened, .window = window, .element = element});
  }

private:
  using Place = std::pair<std::uint32_t, std::uint32_t>; // Window and element.

  // Good enough for what apps are called, and what is written on buttons.
  static std::string lower(const std::string_view text) {
    std::string result{text};
    std::ranges::transform(result, result.begin(), [](const char letter) {
      return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    return result;
  }

  enum class Match { none, part, exact };
  [[nodiscard]] Match compare(const elements::Element& element) const {
    if ((role_ != 0 && static_cast<std::uint8_t>(element.role) != role_) ||
        (!element.isEnabled && !isGone_)) {
      return Match::none;
    }
    auto best = Match::none;
    for (const auto& text : {lower(element.name), lower(element.value)}) {
      const auto match = text == name_                           ? Match::exact
                         : text.find(name_) != std::string::npos ? Match::part
                                                                 : Match::none;
      best = std::max(best, match);
    }
    return best;
  }

  [[nodiscard]] std::optional<Place> find(Memory& memory) const {
    std::vector<std::uint32_t> windows{window_};
    if (window_ == 0) {
      const auto all = memory.windows();
      const auto front = std::ranges::find_if(all, &elements::Window::isFront);
      windows.clear();
      for (const auto& each : all) {
        const bool isIn = app_.empty() ? front != all.end() && each.app == front->app
                                       : lower(each.app).find(app_) != std::string::npos;
        if (isIn) {
          windows.push_back(each.id);
        }
      }
    }
    std::optional<Place> found;
    auto best = Match::none;
    for (const auto window : windows) {
      try {
        for (const auto& element : memory.read(window).elements) {
          if (const auto match = compare(element); match > best) {
            found = Place{window, element.id};
            best = match;
          }
        }
      } catch (const elements::Problem&) {
        continue; // It was closed meanwhile.
      }
    }
    return found;
  }

  std::uint32_t number_;
  std::uint32_t window_;
  std::uint8_t role_;
  bool isGone_;
  std::chrono::milliseconds steady_;
  net::Time until_;
  std::string app_;
  std::string name_;
  std::optional<Place> last_{};
  net::Time since_{};
};

// Reads a window until nothing changes in it any more.
class Calming {
public:
  explicit Calming(const AskElements& ask)
      : number_{ask.number}, window_{ask.window}, calm_{ask.calm},
        until_{net::Clock::now() + std::chrono::milliseconds{ask.most}} {}

  std::optional<net::Bytes> look(Memory& memory) {
    auto tree = memory.read(window_);
    const auto now = net::Clock::now();
    if (!last_ || tree.elements != last_->elements) {
      since_ = now;
      last_ = std::move(tree);
    }
    return now - since_ >= calm_ || now >= until_ ? std::optional{toBytes(number_, *last_)}
                                                  : std::nullopt;
  }

private:
  std::uint32_t number_;
  std::uint32_t window_;
  std::chrono::milliseconds calm_;
  net::Time until_;
  std::optional<elements::Tree> last_{};
  net::Time since_{};
};

// Puts text into a field, and nowhere else.
class Typing {
public:
  Typing(elements::Reader& reader, input::Injector& injector, const std::uint32_t window,
         const std::uint32_t element, const bool isSecret, const std::atomic<bool>& mayAct,
         std::atomic<net::Time>& typedAt)
      : reader_{reader}, injector_{injector}, window_{window}, element_{element},
        isSecret_{isSecret}, mayAct_{mayAct}, typedAt_{typedAt} {}

  void run(const std::string& text) {
    const auto before = check();
    if (isSecret_ && fill(text)) {
      return;
    }
    focus();
    if (isSecret_ && before.letters.value_or(0) > 0) {
      throw elements::Problem{"there is something in the field already, so clear it first"};
    }
    // A secret letter by letter, so that at most one goes somewhere else. Other text only as
    // carefully as is still quick.
    const std::size_t atOnce = isSecret_ ? 1 : kAtOnce;
    std::size_t done = 0;
    bool tellsLetters = true;
    for (std::size_t at = 0; at < text.size();) {
      const auto end = after(text, at, atOnce);
      auto now = check();
      // An app that is busy does not say for a moment where the keyboard is.
      if (!now.hasKeyboard && !within(kHesitation, [&] { return (now = check()).hasKeyboard; })) {
        lostAfter(done);
      }
      typedAt_ = net::Clock::now();
      injector_.write(text.substr(at, end - at));
      done += count(text, at, end);
      // Nothing should be on its way when something takes the keyboard.
      if (tellsLetters && now.letters && !arrived(*now.letters)) {
        if (!check().hasKeyboard) {
          lostAfter(done);
        }
        if (isSecret_) {
          throw elements::Problem{"the field did not take letter " + std::to_string(done)};
        }
        tellsLetters = false; // Such as one that is full, or changes what someone types.
      }
      at = end;
    }
  }

private:
  // So little is lost if something else gets the keyboard in the middle.
  static constexpr std::size_t kAtOnce = 20;
  // An app that is not done by then has hung, or does not do it.
  static constexpr auto kPatience = std::chrono::milliseconds{1000};
  // An app that is busy says for a moment that nothing has the keyboard.
  static constexpr auto kHesitation = std::chrono::milliseconds{300};
  static constexpr auto kLookEvery = std::chrono::milliseconds{5}; // Less than a picture.

  // So many letters of UTF-8 further.
  static std::size_t after(const std::string& text, std::size_t at, std::size_t letters) {
    for (; at < text.size() && letters > 0; --letters) {
      for (++at; at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80;) {
        ++at;
      }
    }
    return at;
  }
  static std::size_t count(const std::string& text, std::size_t at, const std::size_t end) {
    std::size_t letters = 0;
    for (; at < end; at = after(text, at, 1)) {
      ++letters;
    }
    return letters;
  }

  static bool within(const std::chrono::milliseconds time, const auto& isSo) {
    for (const auto end = net::Clock::now() + time; !isSo();) {
      if (net::Clock::now() >= end) {
        return false;
      }
      std::this_thread::sleep_for(kLookEvery);
    }
    return true;
  }

  [[nodiscard]] elements::Reader::Field check() const {
    if (!mayAct_) {
      throw elements::Problem{"someone there stopped it"};
    }
    const auto field = reader_.field(window_, element_);
    if (isSecret_ && field.role != elements::Role::password) {
      throw elements::Problem{"this is no password field, and everyone could read it there"};
    }
    return field;
  }

  [[nodiscard]] bool tryTo(const elements::Act what, const std::string& text = {}) const {
    try {
      reader_.act(window_, element_, what, text);
      return true;
    } catch (const elements::Problem&) {
      return false;
    }
  }

  // Straight into it, so that no key can go anywhere else. False if the app does not let us.
  bool fill(const std::string& text) const {
    if (!tryTo(elements::Act::fill, text)) {
      return false;
    }
    const auto wanted = count(text, 0, text.size());
    // Some say yes and do nothing. Where nobody knows how much is in it, typing would do it twice.
    return within(kPatience / 2, [&] { return check().letters.value_or(wanted) == wanted; });
  }

  void focus() const {
    if (check().hasKeyboard) {
      return;
    }
    static_cast<void>(tryTo(elements::Act::focus)); // Maybe it gets it all the same.
    if (!within(kPatience, [&] { return check().hasKeyboard; })) {
      lostAfter(0);
    }
  }

  [[nodiscard]] bool arrived(const std::size_t before) const {
    return within(kPatience, [&] { return check().letters.value_or(before) != before; });
  }

  [[noreturn]] void lostAfter(const std::size_t letters) const {
    throw elements::Problem{"the field does not have the keyboard, but " + reader_.keyboardOwner() +
                            " does. " +
                            (letters == 0 ? "Nothing was typed"
                                          : "It stopped after letter " + std::to_string(letters))};
  }

  elements::Reader& reader_;
  input::Injector& injector_;
  std::uint32_t window_;
  std::uint32_t element_;
  bool isSecret_;
  const std::atomic<bool>& mayAct_;
  std::atomic<net::Time>& typedAt_;
};

} // namespace

// All on one thread.
struct ElementsHost::Tools {
  Memory memory;
  const MakeHands& makeHands;
  Work& work;
  std::unique_ptr<behind::Hands> made{};
  std::optional<input::KeyGuard> guard{};

  // Before something is done in a window behind others.
  void keepKeyboard(const std::uint32_t window) {
    const auto found = memory.find(window);
    if (!found || found->isFront || found->process == 0) {
      return;
    }
    if (!guard) {
      guard.emplace();
    }
    guard->watch(static_cast<int>(found->process));
  }
  behind::Hands& hands() {
    if (!made) {
      made = makeHands();
    }
    return *made;
  }
  void show(std::uint32_t window, const std::optional<elements::Place>& at);
  elements::Window windowOf(const std::uint32_t number) {
    if (auto found = memory.find(number)) {
      return std::move(*found);
    }
    throw elements::Problem{"there is no such window any more"};
  }
};

struct ElementsHost::Work {
  std::atomic<bool> mayRead{};
  std::atomic<bool> mayAct{};
  std::atomic<net::Time> typedAt{net::Time::min()};
  std::mutex mutex; // For the rest.
  Working working;
  std::condition_variable changed;
  bool isOver{};
  std::function<void()> wake;           // Nothing once it is over.
  std::multimap<net::Time, Task> tasks; // By when it is their turn.
  std::vector<net::Bytes> answers;

  void run(const Make& make, const MakeHands& makeHands) {
    // One that waits does not hold up the others.
    constexpr auto kTryAgainAfter = std::chrono::milliseconds{50};
    std::unique_ptr<elements::Reader> reader;
    if (!journal::guard("reader", [&] { reader = make(); })) {
      return;
    }
    Tools tools{.memory = Memory{*reader}, .makeHands = makeHands, .work = *this};
    std::unique_lock lock{mutex};
    while (!isOver) {
      if (tasks.empty()) {
        changed.wait(lock);
        continue;
      }
      if (const auto at = tasks.begin()->first; at > net::Clock::now()) {
        changed.wait_until(lock, at);
        continue;
      }
      auto task = std::move(tasks.begin()->second);
      tasks.erase(tasks.begin());
      lock.unlock();
      std::optional<net::Bytes> answer;
      const bool isFine = journal::guard("window", [&] { answer = task(tools); });
      lock.lock();
      if (isOver) {
        return;
      }
      if (!isFine) {
        continue;
      }
      if (answer) {
        answers.push_back(std::move(*answer));
        wake();
      } else {
        tasks.emplace(net::Clock::now() + kTryAgainAfter, std::move(task));
      }
    }
  }
};

void ElementsHost::Tools::show(const std::uint32_t window,
                               const std::optional<elements::Place>& at) {
  const auto found = memory.find(window);
  const std::scoped_lock lock{work.mutex};
  // Keys have no place, so it stays where it was.
  const auto before = work.working.window == window ? work.working.at
                      : found                       ? found->place
                                                    : elements::Place{};
  work.working = {
      .window = window, .app = found ? found->app : std::string{}, .at = at.value_or(before)};
}

ElementsHost::Working ElementsHost::working() const {
  if (!work_) {
    return {};
  }
  const std::scoped_lock lock{work_->mutex};
  return work_->working;
}

net::Time ElementsHost::typedAt() const {
  return work_ ? work_->typedAt.load() : net::Time::min();
}

ElementsHost::ElementsHost(std::function<void()> wake, Make make, MakeInjector makeInjector,
                           MakeHands makeHands)
    : wake_{std::move(wake)}, make_{std::move(make)}, makeInjector_{std::move(makeInjector)},
      makeHands_{std::move(makeHands)} {}

ElementsHost::~ElementsHost() {
  if (work_) {
    const std::scoped_lock lock{work_->mutex};
    work_->isOver = true;
    work_->mayAct = false;
    work_->changed.notify_one();
  }
}

void ElementsHost::allow(const bool reading, const bool acting) {
  mayRead_ = reading;
  mayAct_ = reading && acting;
  if (work_) { // Also for what goes on already, such as in the middle of a word.
    work_->mayRead = mayRead_;
    work_->mayAct = mayAct_;
  }
}

void ElementsHost::add(Task task) {
  if (!work_) {
    work_ = std::make_shared<Work>();
    work_->wake = wake_;
    work_->mayRead = mayRead_;
    work_->mayAct = mayAct_;
    std::thread{[work = work_, make = make_, makeHands = makeHands_] {
      work->run(make, makeHands);
    }}.detach();
  }
  const std::scoped_lock lock{work_->mutex};
  if (work_->tasks.size() < kMostWaiting) {
    work_->tasks.emplace(net::Clock::now(), std::move(task));
    work_->changed.notify_one();
  }
}

bool ElementsHost::on(const net::ByteView message, net::Link& link) {
  enum class Needs { reading, acting };
  const auto start = [&](const std::uint32_t number, const Needs needs, auto what) {
    constexpr auto kNotAllowed = "someone there has to allow it first";
    if (!(needs == Needs::acting ? mayAct_ : mayRead_)) {
      link.send(net::Stream::bulk, sorry(number, kNotAllowed));
      return;
    }
    add([number, needs, what = std::move(what)](Tools& tools) mutable -> std::optional<net::Bytes> {
      const auto& work = tools.work;
      if (!(needs == Needs::acting ? work.mayAct : work.mayRead)) {
        return sorry(number, kNotAllowed);
      }
      try {
        std::optional<net::Bytes> answer = what(tools);
        // Reading takes a while, and someone may have taken it back since.
        if (needs == Needs::reading && !work.mayRead) {
          return sorry(number, kNotAllowed);
        }
        return answer;
      } catch (const elements::Problem& problem) {
        return sorry(number, problem.what());
      } catch (const std::exception& error) {
        journal::write("error", {{"where", "window"}, {"what", error.what()}});
        return sorry(number, "it did not work");
      }
    });
  };
  const auto refuses = [&](const std::uint32_t number, const std::uint32_t window) {
    if (!ask_ || !mayAct_ || ask_(window)) {
      return false;
    }
    link.send(
        net::Stream::bulk,
        toBytes(Acted{.number = number, .why = "the person there took it over", .taken = true}));
    return true;
  };
  if (const auto ask = kapb::decode<AskWindows>(message)) {
    start(ask->number, Needs::reading,
          [number = ask->number](Tools& tools) { return toBytes(number, tools.memory.windows()); });
    return true;
  }
  if (const auto ask = kapb::decode<AskElements>(message)) {
    start(ask->number, Needs::reading,
          [calming = Calming{*ask}](Tools& tools) mutable { return calming.look(tools.memory); });
    return true;
  }
  if (const auto wanted = kapb::decode<AwaitElement>(message)) {
    start(wanted->number, Needs::reading, [awaiting = Awaiting{*wanted}](Tools& tools) mutable {
      return awaiting.look(tools.memory);
    });
    return true;
  }
  if (const auto act = kapb::decode<ActOn>(message)) {
    if (refuses(act->number, act->window)) {
      return true;
    }
    start(act->number, Needs::acting,
          [number = act->number, window = act->window, element = act->element, what = act->what,
           text = std::string{act->text}, makeInjector = makeInjector_](Tools& tools) {
            auto& reader = tools.memory.reader();
            if (what != What::show) { // That is for what is not in sight.
              tools.memory.check(window, element);
            }
            tools.show(window, tools.memory.placeOf(window, element));
            if (what == What::type || what == What::secret) {
              auto injector = makeInjector();
              if (!injector) {
                throw elements::Problem{"the system does not allow the keyboard yet"};
              }
              Typing{reader,
                     *injector,
                     window,
                     element,
                     what == What::secret,
                     tools.work.mayAct,
                     tools.work.typedAt}
                  .run(text);
            } else {
              if (what != What::focus) { // That comes to the front.
                tools.keepKeyboard(window);
              }
              reader.act(window, element, static_cast<elements::Act>(what), text);
            }
            return sorry(number, {});
          });
    return true;
  }
  if (const auto ask = kapb::decode<AskPicture>(message)) {
    start(ask->number, Needs::reading, [number = ask->number, window = ask->window](Tools& tools) {
      const auto picture = image::toImage(tools.hands().picture(tools.windowOf(window)));
      return toBytes(WindowPicture{.number = number,
                                   .width = static_cast<std::uint32_t>(picture.size.width),
                                   .height = static_cast<std::uint32_t>(picture.size.height),
                                   .jpeg = std::as_bytes(std::span{picture.jpeg})});
    });
    return true;
  }
  if (const auto use = kapb::decode<UseWindow>(message)) {
    std::vector<input::Key> keys;
    for (const auto each : use->keys) {
      keys.push_back(each.key);
    }
    const auto place = [](const std::uint32_t x, const std::uint32_t y) {
      return behind::Place{std::min(x / kWhole, 1.0), std::min(y / kWhole, 1.0)};
    };
    if (use->what != InWindow::open && refuses(use->number, use->window)) {
      return true;
    }
    start(use->number, Needs::acting,
          [number = use->number, window = use->window, what = use->what,
           button = static_cast<input::Button>(use->button),
           times = std::clamp<int>(use->times, 1, 3), at = place(use->x, use->y),
           to = place(use->toX, use->toY), right = use->right, down = use->down, keys,
           text = std::string{use->text}, with = std::string{use->with}](Tools& tools) {
            auto& hands = tools.hands();
            if (what == InWindow::open) {
              hands.open(text, with);
              return sorry(number, {});
            }
            const auto found = tools.windowOf(window);
            const bool hasPlace = what == InWindow::click || what == InWindow::drag ||
                                  what == InWindow::scroll || what == InWindow::point;
            if (hasPlace) {
              const auto& [left, top, width, height] = found.place;
              tools.show(window, elements::Place{.left = left + static_cast<int>(at.x * width),
                                                 .top = top + static_cast<int>(at.y * height)});
            } else {
              tools.show(window, std::nullopt);
            }
            if (what != InWindow::front) {
              tools.keepKeyboard(window);
            }
            switch (what) {
            case InWindow::click:
              hands.click(found, at, button, times);
              break;
            case InWindow::drag:
              hands.drag(found, at, to);
              break;
            case InWindow::scroll:
              hands.scroll(found, at, right, down);
              break;
            case InWindow::point:
              hands.point(found, at);
              break;
            case InWindow::press:
              hands.press(found, keys);
              break;
            case InWindow::write:
              hands.write(found, text);
              break;
            case InWindow::open: // Not in a window.
              break;
            case InWindow::front:
              tools.memory.reader().bringToFront(window);
              break;
            }
            return sorry(number, {});
          });
    return true;
  }
  return false;
}

void ElementsHost::update(net::Link& link) {
  if (!work_) {
    return;
  }
  std::vector<net::Bytes> answers;
  {
    const std::scoped_lock lock{work_->mutex};
    answers = std::exchange(work_->answers, {});
  }
  for (const auto& answer : answers) {
    link.send(net::Stream::bulk, answer);
  }
}

} // namespace session
