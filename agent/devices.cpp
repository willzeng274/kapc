#include "devices.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <cctype>
#include <string_view>
#include <thread>
#include <utility>

namespace agent {
namespace {

using namespace std::chrono_literals;
using app::Notice;
using app::Stage;
using session::Access;

constexpr std::string_view kWhenItGoesOn = "Wait with {\"wait\": {\"person\": true}}, which ends "
                                           "when they are away or give it back. If they "
                                           "tell you to go on, use go_on.";
// Programs do not notice a click that is over at once.
constexpr auto kHold = 30ms;
constexpr int kDragSteps = 12; // Programs see where it goes on its way.
// Devices that are there connect well within this time after the start.
constexpr auto kFirstLook = 1s;
// Only just after the start is there no connection to the relay yet.
constexpr auto kRelayPatience = 5s;
constexpr auto kLookAtRelayEvery = 50ms; // Nobody notices this much.

std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(), [](const unsigned char each) {
    return static_cast<char>(std::tolower(each));
  });
  return text;
}

} // namespace

Devices::Devices(Options options)
    : options_{std::move(options)},
      node_{options_.port,
            options_.settings,
            {},
            {.onView =
                 [this](app::View view) {
                   const std::scoped_lock lock{mutex_};
                   view_ = std::move(view);
                   changed_.notify_all();
                 },
             .onPicture =
                 [this](const net::Key& key, video::Picture picture) {
                   const std::scoped_lock lock{mutex_};
                   auto& seen = seen_[key];
                   seen.picture = std::move(picture);
                   seen.at = net::Clock::now();
                   ++seen.sinceInput;
                   changed_.notify_all();
                 },
             .onCopied = [](const auto&) {},
             .onSettings = options_.onSettings,
             .onTalk = [](const auto&, const auto&) {},
             .onNotice =
                 [this](const Notice& notice) {
                   if (notice.what == Notice::What::refused || notice.what == Notice::What::ended) {
                     const std::scoped_lock lock{mutex_};
                     refused_.insert(notice.key);
                     changed_.notify_all();
                   }
                 },
             .onOrder =
                 [this](const net::Key&, const session::Order& order) {
                   const std::scoped_lock lock{mutex_};
                   for (auto& waiting : waiting_) {
                     if (waiting.id == order.id) {
                       waiting.order = order;
                     }
                   }
                   changed_.notify_all();
                 },
             .portOfOthers = options_.portOfOthers,
             .takesCalls = false,
             .isProgram = true},
            options_.usesRelay} {}

std::vector<app::Computer> Devices::list() {
  std::unique_lock lock{mutex_};
  std::vector<app::Computer> known;
  changed_.wait_until(lock, startedAt_ + kFirstLook, [&] {
    known.clear();
    std::ranges::copy_if(view_.computers, std::back_inserter(known), &app::Computer::known);
    return known.size() >= options_.settings.known.size() &&
           std::ranges::all_of(known,
                               [](const auto& one) { return one.stage == Stage::connected; });
  });
  return known;
}

bool Devices::share(const std::string& device, const Share& share) {
  std::unique_lock lock{mutex_};
  const auto& there = find(device);
  if (there.stage != Stage::connected || !there.about) {
    throw Problem{device + " has to be online for this."};
  }
  const bool isAllowed = there.about->share == session::Allows::yes;
  const auto until = share.time ? std::chrono::system_clock::now() + *share.time
                                : std::chrono::system_clock::time_point{};
  const session::Introduction introduction{share.invitation, share.may, until};
  node_.tell([key = there.key, introduction](app::Node& node) { node.share(key, introduction); });
  return isAllowed;
}

std::string Devices::idFor(const std::string& device) {
  try {
    return idOf(keyOf(device));
  } catch (const Problem&) {
    return {};
  }
}

session::Order Devices::run(const std::string& device, const session::CommandId& id,
                            const shell::Wish& wish, const std::chrono::seconds patience) {
  std::unique_lock lock{mutex_};
  const auto& there = find(device);
  if (there.stage != Stage::connected) {
    throw Problem{device + " is not online."};
  }
  if (there.about && there.about->isClosed) {
    throw Problem{"Someone at " + device + " stopped everyone. Ask them before you try again."};
  }
  const auto waiting = waiting_.insert(waiting_.end(), Waiting{.id = id});
  const auto& order = waiting->order;
  node_.tell([key = there.key, id, wish](app::Node& node) { node.run(key, id, wish); });
  changed_.wait(lock, [&] { return order.has_value(); }); // The node knows how far it is.
  changed_.wait_for(lock, patience, [&] {
    // Whoever looks again gives the person some time.
    return order->isOver() || (order->waits && !wish.command.empty());
  });
  auto result = std::move(*waiting->order);
  waiting_.erase(waiting);
  return result;
}

void Devices::stopCommand(const std::string& device, const session::CommandId& id) {
  node_.tell([key = keyOf(device), id](app::Node& node) { node.stopCommand(key, id); });
}

session::PortGuest::State Devices::openPort(const std::string& device, const std::uint16_t port,
                                            const session::PortGuest::Port& wanted) {
  using State = session::PortGuest::State;
  std::unique_lock lock{mutex_};
  const auto& there = find(device);
  const auto key = there.key;
  if (there.stage != Stage::connected) {
    throw Problem{device + " is not online."};
  }
  auto state = State::asked;
  node_.tell([key, port, wanted](app::Node& node) { node.openPort(key, port, wanted); });
  waitFor(lock, [&] {
    const auto found = std::ranges::find(view_.computers, key, &app::Computer::key);
    const auto known =
        found == view_.computers.end() ? decltype(found->portsThere){} : found->portsThere;
    const auto at = known.find(port);
    state =
        at == known.end() || at->second.target != wanted.target ? State::asked : at->second.state;
    return state != State::asked;
  });
  return state;
}

void Devices::closePort(const std::string& device, const std::uint16_t port) {
  node_.tell([key = keyOf(device), port](app::Node& node) { node.closePort(key, port); });
}

session::Invitation Devices::invite(std::vector<std::string> addresses) {
  const auto end = net::Clock::now() + (options_.usesRelay ? kRelayPatience : 0s);
  auto relay = node_.relayAddress();
  for (; !relay && net::Clock::now() < end; relay = node_.relayAddress()) {
    std::this_thread::sleep_for(kLookAtRelayEvery);
  }
  if (relay) {
    addresses.push_back(*relay);
  }
  std::optional<session::Invitation> invitation;
  node_.tell([&, addresses = std::move(addresses)](app::Node& node) {
    node.invite(addresses, session::kInvitationIsGoodFor, [&](const auto& made) {
      const std::scoped_lock lock{mutex_};
      invitation = made;
      changed_.notify_all();
    });
  });
  std::unique_lock lock{mutex_};
  changed_.wait(lock, [&] { return invitation.has_value(); });
  return *invitation;
}

void Devices::forget(const std::string& device) {
  node_.tell([key = keyOf(device)](app::Node& node) { node.forget(key); });
}

const app::Computer& Devices::find(const std::string& device) const {
  const auto wanted = lower(device);
  const app::Computer* found = nullptr;
  for (const auto& computer : view_.computers) {
    if (computer.known &&
        (lower(computer.name) == wanted || (!wanted.empty() && idOf(computer.key) == wanted))) {
      if (found != nullptr) {
        throw Problem{"More than one device is called " + device + ". Use its id."};
      }
      found = &computer;
    }
  }
  if (found == nullptr) {
    throw Problem{"There is no device called " + device + ". Look at the list of devices."};
  }
  return *found;
}

net::Key Devices::keyOf(const std::string& device) {
  const std::scoped_lock lock{mutex_};
  return find(device).key;
}

bool Devices::waitFor(std::unique_lock<std::mutex>& lock, const std::function<bool()>& happened) {
  return changed_.wait_for(lock, options_.patience, happened);
}

void Devices::use(const net::Key& key, const bool controls) {
  std::unique_lock lock{mutex_};
  const auto id = idOf(key);
  const auto name = find(id).name;
  if (find(id).stage != Stage::connected) {
    throw Problem{name + " is not connected. It may be asleep, off or without a network."};
  }
  refused_.erase(key);
  usedAt_[key] = net::Clock::now();
  if (!find(id).use) {
    seen_.erase(key);
    node_.tell([key](app::Node& node) {
      node.use(key);
      node.changeUse(key, [](app::Use& use) {
        use.clipboard = false;
        use.listen = false;
      });
    });
  }
  const auto isRefused = [&] { return refused_.contains(key); };
  const auto isReady = [&] {
    const auto& computer = find(id);
    return controls ? computer.mayControl == true && computer.mayUseMouse && computer.mayUseKeys
                    : seen_.contains(key) && computer.dark == session::Dark::no;
  };
  if (waitFor(lock, [&] { return isRefused() || isReady(); }) && !isRefused()) {
    return;
  }
  const auto& computer = find(id);
  if (isRefused()) {
    throw Problem{"The person at " + name + " did not allow it, or stopped it."};
  }
  if (computer.ours != Access::allowed || controls || computer.dark == session::Dark::notAllowed) {
    throw Problem{std::string{controls ? "The mouse and the keyboard of " : "The screen of "} +
                  name +
                  " cannot be used yet. Someone there has to answer the question on it, and then "
                  "allow it in the system. Ask them, and try again."};
  }
  throw Problem{"There is no picture of " + name +
                " yet. Its screen may be off or locked, or the network is slow. Try again."};
}

video::Picture Devices::look(const std::string& device, const std::optional<std::uint32_t> screen) {
  const auto key = keyOf(device);
  use(key, false);
  if (screen) {
    std::unique_lock lock{mutex_};
    if (find(idOf(key)).watched != *screen) {
      seen_.erase(key);
      node_.tell([key, screen](app::Node& node) {
        node.changeUse(key, [&](app::Use& use) { use.screen = screen; });
      });
      if (!waitFor(lock,
                   [&] { return find(idOf(key)).watched == *screen && seen_.contains(key); })) {
        throw Problem{device + " has no such screen."};
      }
    }
  }
  std::unique_lock lock{mutex_};
  const auto isCalm = settle(key, lock);
  if (!isCalm) { // The last picture could be from long before.
    throw Problem{device + " did not answer in time, so nothing says what is on its screen now. "
                           "Steps that were sent may have been done. Look again."};
  }
  const auto& seen = seen_[key];
  if (!waitFor(lock, [&] { return seen.picture.has_value(); })) {
    throw Problem{"There is no picture of " + device + " any more. Try again."};
  }
  const auto now = net::Clock::now();
  journal::write("looked", {{"id", idOf(key)},
                            {"calm", *isCalm},
                            {"newest_ms", now - seen.at},
                            {"since_input_ms", now - std::max(seen.inputAt, startedAt_)},
                            {"pictures_since_input", seen.sinceInput}});
  return *seen.picture;
}

std::optional<bool> Devices::settle(const net::Key& key, std::unique_lock<std::mutex>& lock) {
  // Shared, because it can come after this gave up.
  const auto isCalm = std::make_shared<std::optional<bool>>();
  const auto most = std::chrono::duration_cast<std::chrono::milliseconds>(options_.patience / 10);
  node_.tell([this, key, isCalm, most](app::Node& node) {
    node.settle(key, options_.calm, most, [this, isCalm](const bool calm) {
      const std::scoped_lock inner{mutex_};
      *isCalm = calm;
      changed_.notify_all();
    });
  });
  // Twice as long, for the way there and back on a slow network.
  changed_.wait_for(lock, 2 * most, [&] { return isCalm->has_value(); });
  return *isCalm;
}

session::ElementsGuest::Content Devices::ask(const net::Key& key, const app::Node::Ask& question,
                                             const std::chrono::milliseconds longer) {
  const auto answer = std::make_shared<std::optional<session::ElementsGuest::Content>>();
  std::unique_lock lock{mutex_};
  node_.tell([this, key, question, answer](app::Node& node) {
    node.ask(key, question, [this, answer](const auto& content) {
      const std::scoped_lock inner{mutex_};
      *answer = content;
      changed_.notify_all();
    });
  });
  if (!changed_.wait_for(lock, options_.patience + longer, [&] { return answer->has_value(); })) {
    throw Problem{"There was no answer. The app may hang, or the device has an older kapc."};
  }
  if (const auto* const outcome = std::get_if<session::Outcome>(&**answer);
      outcome != nullptr && !outcome->why.empty()) {
    auto why = outcome->why + ".";
    why.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(why.front())));
    throw Problem{outcome->isTaken ? why + " " + std::string{kWhenItGoesOn} : why};
  }
  return std::move(**answer);
}

std::vector<elements::Window> Devices::windows(const std::string& device) {
  const auto key = keyOf(device);
  use(key, false);
  return std::get<std::vector<elements::Window>>(
      ask(key, [](auto& guest, auto& link) { return guest.askWindows(link); }));
}

elements::Tree Devices::read(const std::string& device, const std::uint32_t window) {
  const auto key = keyOf(device);
  use(key, false);
  // Apps that never rest, such as with a clock, are taken as they are after a while.
  const auto calm = options_.calm / 2;
  const auto most = std::chrono::duration_cast<std::chrono::milliseconds>(options_.patience / 10);
  return std::get<elements::Tree>(ask(
      key, [=](auto& guest, auto& link) { return guest.askElements(window, calm, most, link); }));
}

image::Image Devices::look(const std::string& device, const std::uint32_t window) {
  const auto key = keyOf(device);
  use(key, false);
  return std::get<image::Image>(
      ask(key, [=](auto& guest, auto& link) { return guest.askPicture(window, link); }));
}

void Devices::use(const std::string& device, const std::uint32_t window, const Use& what) {
  const auto key = keyOf(device);
  use(key, true);
  static_cast<void>(
      ask(key, [=](auto& guest, auto& link) { return guest.use(window, what, link); }));
}

void Devices::type(const std::string& device, const std::uint32_t window,
                   const std::uint32_t element, const std::string& text, const bool isSecret) {
  const auto key = keyOf(device);
  use(key, true);
  // Each letter of a secret is checked on its way.
  const auto longer = std::chrono::milliseconds{50} * static_cast<int>(text.size());
  static_cast<void>(ask(
      key,
      [=](auto& guest, auto& link) { return guest.type(window, element, text, isSecret, link); },
      longer));
}

Devices::Awaited Devices::await(const std::string& device, const Wanted& wanted) {
  const auto key = keyOf(device);
  use(key, false);
  return std::get<Awaited>(ask(
      key, [wanted](auto& guest, auto& link) { return guest.await(wanted, link); }, wanted.most));
}

bool Devices::awaitPicture(const std::string& device, const std::chrono::milliseconds most,
                           const IsWanted& isWanted) {
  const auto key = keyOf(device);
  use(key, false);
  std::unique_lock lock{mutex_};
  const auto& seen = seen_[key];
  const auto end = net::Clock::now() + most;
  auto last = net::Time::min();
  while (changed_.wait_until(lock, end, [&] { return seen.picture && seen.at != last; })) {
    last = seen.at;
    const auto now = *seen.picture;
    lock.unlock();
    if (isWanted(now)) {
      return true;
    }
    lock.lock();
  }
  return false;
}

void Devices::act(const std::string& device, const std::uint32_t window,
                  const std::uint32_t element, const elements::Act what, const std::string& text) {
  const auto key = keyOf(device);
  use(key, true);
  static_cast<void>(ask(
      key, [=](auto& guest, auto& link) { return guest.act(window, element, what, text, link); }));
}

std::optional<video::Picture> Devices::newest(const std::string& device) {
  const auto key = keyOf(device);
  const std::scoped_lock lock{mutex_};
  const auto seen = seen_.find(key);
  return seen == seen_.end() ? std::nullopt : seen->second.picture;
}

void Devices::control(const std::string& device,
                      std::function<void(session::Controller&, net::Link&, std::uint32_t)> what) {
  const auto key = keyOf(device);
  use(key, true);
  std::unique_lock lock{mutex_};
  const auto& computer = find(idOf(key));
  if (!computer.isOurTurn) {
    throw Problem{"The person there took it over. " + std::string{kWhenItGoesOn}};
  }
  const auto screen = computer.watched;
  bool isDone = false;
  node_.tell([&](app::Node& node) {
    node.control(key, [&](auto& controller, auto& link) { what(controller, link, screen); });
    const std::scoped_lock inner{mutex_};
    isDone = true;
    changed_.notify_all();
  });
  changed_.wait(lock, [&] { return isDone; });
  auto& seen = seen_[key];
  seen.inputAt = net::Clock::now();
  seen.sinceInput = 0;
}

void Devices::move(const std::string& device, const Point& to) {
  control(device, [&](auto& controller, auto& link, const auto screen) {
    controller.move({screen, to.x, to.y}, link);
  });
}

void Devices::click(const std::string& device, const Point& at, const input::Button button,
                    const int times) {
  move(device, at);
  std::this_thread::sleep_for(kHold); // Some programs only then see what is below.
  for (int time = 1; time <= times; ++time) {
    for (const bool down : {true, false}) {
      control(device, [&](auto& controller, auto& link, auto) {
        controller.button(button, down, time, link);
      });
      std::this_thread::sleep_for(kHold);
    }
  }
}

void Devices::drag(const std::string& device, const Point& from, const Point& to) {
  const auto hold = [&](const bool down) {
    control(device, [&](auto& controller, auto& link, auto) {
      controller.button(input::Button::left, down, 1, link);
    });
    std::this_thread::sleep_for(kHold);
  };
  move(device, from);
  std::this_thread::sleep_for(kHold);
  hold(true);
  for (int step = 1; step <= kDragSteps; ++step) {
    const double part = static_cast<double>(step) / kDragSteps;
    move(device, {from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part});
    std::this_thread::sleep_for(kHold / 2);
  }
  hold(false);
}

void Devices::scroll(const std::string& device, const Point& at, const int right, const int down) {
  move(device, at);
  std::this_thread::sleep_for(kHold);
  control(device, [&](auto& controller, auto& link, auto) {
    controller.scroll(right * input::kScrollStep, down * input::kScrollStep, false, link);
  });
}

bool Devices::awaitTurn(const std::string& device, const std::chrono::milliseconds most) {
  const auto key = keyOf(device);
  use(key, false);
  std::unique_lock lock{mutex_};
  return changed_.wait_for(lock, most, [&] { return find(idOf(key)).isOurTurn; });
}

void Devices::goOn(const std::string& device) {
  const auto key = keyOf(device);
  node_.tell([key](app::Node& node) { node.goOn(key); });
  std::unique_lock lock{mutex_};
  waitFor(lock, [&] { return find(idOf(key)).isOurTurn; });
}

void Devices::write(const std::string& device, const std::string& text) {
  control(device, [&](auto& controller, auto& link, auto) { controller.write(text, link); });
}

void Devices::press(const std::string& device, const std::vector<input::Key>& keys) {
  const auto set = [&](const input::Key key, const bool down) {
    control(device, [&](auto& controller, auto& link, auto) { controller.key(key, down, link); });
  };
  for (const auto key : keys) {
    set(key, true);
  }
  std::this_thread::sleep_for(kHold);
  for (auto key = keys.rbegin(); key != keys.rend(); ++key) {
    set(*key, false);
  }
}

void Devices::stop(const net::Key& key) {
  node_.tell([key](app::Node& node) { node.stopUsing(key); });
  const std::scoped_lock lock{mutex_};
  seen_.erase(key);
  usedAt_.erase(key);
}

void Devices::stopIdle() {
  std::vector<net::Key> idle;
  {
    const std::scoped_lock lock{mutex_};
    for (const auto& [key, at] : usedAt_) {
      if (net::Clock::now() - at > options_.idle) {
        idle.push_back(key);
      }
    }
  }
  std::ranges::for_each(idle, [&](const auto& key) { stop(key); });
}

} // namespace agent
