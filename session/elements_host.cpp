#include <session/elements_host.hpp>

#include "send.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace session {
namespace {

constexpr std::size_t kLongestWhy = 500;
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

// Until something is there, or is gone.
class Awaiting {
public:
  explicit Awaiting(const AwaitElement& wanted)
      : number_{wanted.number}, window_{wanted.window}, role_{wanted.role}, isGone_{wanted.gone},
        steady_{wanted.steady}, until_{net::Clock::now() + std::chrono::milliseconds{wanted.most}},
        app_{lower(wanted.app)}, name_{lower(wanted.name)} {}

  std::optional<net::Bytes> look(elements::Reader& reader) {
    const auto found = find(reader);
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

  [[nodiscard]] std::optional<Place> find(elements::Reader& reader) const {
    std::vector<std::uint32_t> windows{window_};
    if (window_ == 0) {
      const auto all = reader.windows();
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
        for (const auto& element : reader.read(window).elements) {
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

  std::optional<net::Bytes> look(elements::Reader& reader) {
    auto tree = reader.read(window_);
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
         const std::uint32_t element, const bool isSecret, const std::atomic<bool>& mayAct)
      : reader_{reader}, injector_{injector}, window_{window}, element_{element},
        isSecret_{isSecret}, mayAct_{mayAct} {}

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
  static constexpr std::size_t kAtOnce = 20;
  static constexpr auto kPatience = std::chrono::milliseconds{1000};
  static constexpr auto kHesitation = std::chrono::milliseconds{300};
  static constexpr auto kLookEvery = std::chrono::milliseconds{5};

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
};

} // namespace

struct ElementsHost::Work {
  std::atomic<bool> mayAct{};
  std::mutex mutex; // For the rest.
  std::condition_variable changed;
  bool isOver{};
  std::function<void()> wake;           // Nothing once it is over.
  std::multimap<net::Time, Task> tasks; // By when it is their turn.
  std::vector<net::Bytes> answers;

  void run(const Make& make) {
    // One that waits does not hold up the others.
    constexpr auto kTryAgainAfter = std::chrono::milliseconds{50};
    const auto reader = make();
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
      auto answer = task(*reader, mayAct);
      lock.lock();
      if (isOver) {
        return;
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

ElementsHost::ElementsHost(std::function<void()> wake, Make make, MakeInjector makeInjector)
    : wake_{std::move(wake)}, make_{std::move(make)}, makeInjector_{std::move(makeInjector)} {}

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
  if (work_) {
    work_->mayAct = mayAct_; // Also in the middle of a word.
  }
}

void ElementsHost::add(Task task) {
  if (!work_) {
    work_ = std::make_shared<Work>();
    work_->wake = wake_;
    work_->mayAct = mayAct_;
    std::thread{[work = work_, make = make_] { work->run(make); }}.detach();
  }
  const std::scoped_lock lock{work_->mutex};
  if (work_->tasks.size() < kMostWaiting) {
    work_->tasks.emplace(net::Clock::now(), std::move(task));
    work_->changed.notify_one();
  }
}

bool ElementsHost::on(const net::ByteView message, net::Link& link) {
  const auto start = [&](const std::uint32_t number, const bool isAllowed, auto what) {
    if (!isAllowed) {
      link.send(net::Stream::bulk, sorry(number, "someone there has to allow it first"));
      return;
    }
    add([number, what = std::move(what)](
            elements::Reader& reader,
            const std::atomic<bool>& mayAct) mutable -> std::optional<net::Bytes> {
      try {
        if constexpr (std::is_invocable_v<decltype(what), elements::Reader&>) {
          return what(reader);
        } else {
          return what(reader, mayAct);
        }
      } catch (const elements::Problem& problem) {
        return sorry(number, problem.what());
      }
    });
  };
  if (const auto ask = kapb::decode<AskWindows>(message)) {
    start(ask->number, mayRead_, [number = ask->number](elements::Reader& reader) {
      return toBytes(number, reader.windows());
    });
    return true;
  }
  if (const auto ask = kapb::decode<AskElements>(message)) {
    start(ask->number, mayRead_, [calming = Calming{*ask}](elements::Reader& reader) mutable {
      return calming.look(reader);
    });
    return true;
  }
  if (const auto wanted = kapb::decode<AwaitElement>(message)) {
    start(wanted->number, mayRead_,
          [awaiting = Awaiting{*wanted}](elements::Reader& reader) mutable {
            return awaiting.look(reader);
          });
    return true;
  }
  if (const auto act = kapb::decode<ActOn>(message)) {
    start(act->number, mayAct_,
          [number = act->number, window = act->window, element = act->element, what = act->what,
           text = std::string{act->text}, makeInjector = makeInjector_](
              elements::Reader& reader, const std::atomic<bool>& mayAct) {
            if (what == What::type || what == What::secret) {
              auto injector = makeInjector();
              if (!injector) {
                throw elements::Problem{"the system does not allow the keyboard yet"};
              }
              Typing{reader, *injector, window, element, what == What::secret, mayAct}.run(text);
            } else {
              reader.act(window, element, static_cast<elements::Act>(what), text);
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
