#include <session/commands.hpp>

#include "send.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <utility>

namespace session {
namespace {

using shell::Ended;

// For someone who comes back, or reads slowly.
constexpr std::size_t kMostKept = 1 << 20;
// Whoever repeats a command finds it in this many.
constexpr std::size_t kMostCommands = 64;
// How long a result is there for whoever asks late.
constexpr auto kKeptFor = std::chrono::days{1};
constexpr std::size_t kPart = 32'768; // As in CommandOutput.
// Little enough that everything else gets through at once.
constexpr std::size_t kMostUnsent = 256 * 1024;
constexpr std::size_t kLongestWhy = 500; // Some sentences.

// Forgets the start if it is too much. Returns how much.
std::size_t shorten(std::string& text) {
  const auto more = text.size() > kMostKept ? text.size() - kMostKept : 0;
  text.erase(0, more);
  return more;
}

HowEnded toWire(const Ended::How how) {
  return how == Ended::How::exited    ? HowEnded::exited
         : how == Ended::How::stopped ? HowEnded::stopped
                                      : HowEnded::not_started;
}

Order::State toState(const HowEnded how) {
  switch (how) {
  case HowEnded::exited:
    return Order::State::exited;
  case HowEnded::stopped:
    return Order::State::stopped;
  case HowEnded::not_started:
    return Order::State::notStarted;
  case HowEnded::unknown:
    break;
  }
  return Order::State::unknown;
}

// Drops the oldest that are over. False if there is still no room for another.
template <typename All, typename IsOver> bool makeRoom(All& all, const IsOver& isOver) {
  while (all.size() >= kMostCommands) {
    const auto oldest = std::ranges::find_if(all, [&](const auto& each) { return isOver(*each); });
    if (oldest == all.end()) {
      return false;
    }
    all.erase(oldest);
  }
  return true;
}

} // namespace

// ---- here ----

struct CommandHost::Running {
  CommandId id{};
  shell::Wish wish{};
  std::unique_ptr<shell::Command> command{};
  std::string output{};
  std::uint64_t from{}; // Where that starts.
  std::optional<Ended> ended{};
  bool isUnknown{};
  std::optional<std::uint64_t> sentTo{}; // Nothing while nobody follows it.
  bool isTold{};                         // That it waits, goes on, or how it ended.
  std::optional<net::Time> endToldAt{};

  [[nodiscard]] bool isWaiting() const { return !command && !ended; }
};

CommandHost::CommandHost(Parts parts) : parts_{std::move(parts)} {}
CommandHost::~CommandHost() = default;

CommandHost::Running* CommandHost::find(const CommandId& id) {
  const auto found = std::ranges::find(all_, id, [](const auto& each) { return each->id; });
  return found == all_.end() ? nullptr : found->get();
}

void CommandHost::begin(Running& running) {
  running.isTold = false;
  if (!parts_.isFirstTime(running.id)) {
    running.isUnknown = true;
    running.ended = Ended{};
    return;
  }
  started_.push_back(running.wish.command);
  running.command = parts_.start(running.wish, parts_.wake);
}

void CommandHost::allow(const bool on) {
  if (isAllowed_ && !on) {
    stopAll();
  }
  isAllowed_ = on;
  for (const auto& each : all_) {
    if (on && each->isWaiting()) {
      begin(*each);
    }
  }
}

void CommandHost::stopAll() {
  for (const auto& each : all_) {
    if (each->command) {
      each->command->stop();
    }
  }
  refuse();
}

std::optional<std::string> CommandHost::waiting() const {
  const auto found = std::ranges::find_if(all_, [](const auto& each) { return each->isWaiting(); });
  return found == all_.end() ? std::nullopt : std::optional{(*found)->wish.command};
}

void CommandHost::refuse() {
  for (const auto& each : all_) {
    if (each->isWaiting()) {
      each->ended = Ended{.how = Ended::How::notStarted, .why = "Someone there said no."};
      each->isTold = false;
    }
  }
}

std::vector<std::string> CommandHost::running() const {
  std::vector<std::string> result;
  for (const auto& each : all_) {
    if (each->command && !each->ended) {
      result.push_back(each->wish.command);
    }
  }
  return result;
}

void CommandHost::reconnect() {
  for (const auto& each : all_) {
    each->sentTo.reset();
    each->isTold = false;
  }
}

bool CommandHost::on(const net::ByteView message) {
  if (const auto run = kapb::decode<RunCommand>(message)) {
    auto* running = find(run->id);
    if (running == nullptr) {
      const bool hasRoom = makeRoom(all_, [](const auto& each) { return each.ended.has_value(); });
      const std::u8string folder{run->folder.begin(), run->folder.end()};
      all_.push_back(std::make_unique<Running>(
          Running{.id = run->id, .wish = {std::string{run->command}, folder}}));
      running = all_.back().get();
      if (!hasRoom) {
        running->ended =
            Ended{.how = Ended::How::notStarted, .why = "Too many others run there already."};
      } else if (isAllowed_) {
        begin(*running);
      }
    }
    running->sentTo = running->from;
    running->isTold = false;
    return true;
  }
  if (const auto follow = kapb::decode<FollowCommand>(message)) {
    auto* running = find(follow->id);
    if (running == nullptr) {
      makeRoom(all_, [](const auto& each) { return each.ended.has_value(); });
      all_.push_back(std::make_unique<Running>(
          Running{.id = follow->id, .ended = Ended{}, .isUnknown = true}));
      running = all_.back().get();
    }
    running->sentTo = follow->from;
    running->isTold = false;
    return true;
  }
  if (const auto stop = kapb::decode<StopCommand>(message)) {
    if (auto* const running = find(stop->id)) {
      if (running->command) {
        running->command->stop();
      } else if (!running->ended) {
        running->ended = Ended{.how = Ended::How::stopped};
        running->isTold = false;
      }
    }
    return true;
  }
  return false;
}

void CommandHost::update(net::Link* const link, const net::Time now) {
  std::erase_if(
      all_, [&](const auto& each) { return each->endToldAt && now - *each->endToldAt > kKeptFor; });
  for (const auto& each : all_) {
    auto& running = *each;
    if (running.command && !running.ended) {
      running.output += running.command->take();
      running.from += shorten(running.output);
      if (auto ended = running.command->ended()) {
        journal::write("command_ended", {{"started", ended->how != Ended::How::notStarted},
                                         {"stopped", ended->how == Ended::How::stopped},
                                         {"code", ended->code}});
        running.ended = std::move(ended);
        running.isTold = false;
        running.command.reset();
      }
    }
    if (link == nullptr || !running.sentTo) {
      continue;
    }
    const auto end = running.from + running.output.size();
    auto& sentTo = *running.sentTo;
    sentTo = std::clamp(sentTo, running.from, end);
    while (sentTo < end && link->unsent(net::Stream::bulk) < kMostUnsent) {
      const auto text = std::string_view{running.output}.substr(
          static_cast<std::size_t>(sentTo - running.from), kPart);
      send(CommandOutput{.id = running.id,
                         .at = sentTo,
                         .text = std::as_bytes(std::span{text.data(), text.size()})},
           net::Stream::bulk, *link);
      sentTo += text.size();
    }
    if (running.isTold || sentTo < end) {
      continue;
    }
    if (running.ended) {
      const auto& [how, code, why] = *running.ended;
      send(CommandEnded{.id = running.id,
                        .how = running.isUnknown ? HowEnded::unknown : toWire(how),
                        .code = code,
                        .why = why.substr(0, kLongestWhy)},
           net::Stream::bulk, *link); // After its output.
      running.isTold = true;
      running.endToldAt = now;
    } else if (running.isWaiting()) {
      send(CommandWaits{.id = running.id}, net::Stream::bulk, *link);
      running.isTold = true;
    } else { // Nothing yet, which says that it started.
      send(CommandOutput{.id = running.id, .at = sentTo, .text = {}}, net::Stream::bulk, *link);
      running.isTold = true;
    }
  }
}

// ---- there ----

Order* CommandGuest::find(const CommandId& id) {
  const auto found = std::ranges::find(all_, id, [](const auto& each) { return each->id; });
  return found == all_.end() ? nullptr : found->get();
}
const Order* CommandGuest::find(const CommandId& id) const {
  return const_cast<CommandGuest*>(this)->find(id);
}

void CommandGuest::send(const Order& order, net::Link& link) {
  const auto known = order.from + order.output.size();
  if (order.state == Order::State::sent && !order.wish.command.empty()) {
    const auto folder = order.wish.folder.u8string();
    session::send(RunCommand{.id = order.id,
                             .command = order.wish.command,
                             .folder = std::string{folder.begin(), folder.end()}},
                  net::Stream::control, link);
  } else {
    session::send(FollowCommand{.id = order.id, .from = known}, net::Stream::control, link);
  }
}

const Order& CommandGuest::run(const CommandId& id, const shell::Wish& wish,
                               net::Link* const link) {
  if (const auto* const known = find(id)) {
    return *known; // It is followed until its end.
  }
  makeRoom(all_, [](const auto& each) { return each.isOver(); });
  all_.push_back(std::make_unique<Order>(Order{.id = id, .wish = wish}));
  if (link != nullptr) {
    send(*all_.back(), *link);
  }
  return *all_.back();
}

void CommandGuest::stop(const CommandId& id, net::Link& link) {
  session::send(StopCommand{.id = id}, net::Stream::control, link);
}

void CommandGuest::reconnect(net::Link& link) {
  for (const auto& order : all_) {
    if (!order->isOver()) {
      send(*order, link);
    }
  }
}

void CommandGuest::update(const net::Time now) {
  std::erase_if(
      all_, [&](const auto& order) { return order->isOver() && now - order->overAt > kKeptFor; });
}

const Order* CommandGuest::on(const net::ByteView message, const net::Time now) {
  if (const auto output = kapb::decode<CommandOutput>(message)) {
    auto* const order = find(output->id);
    if (order == nullptr || order->isOver()) {
      return order;
    }
    const auto known = order->from + order->output.size();
    if (output->at < known) {
      return order; // From before the connection was lost.
    }
    if (output->at > known) { // What was between is gone.
      order->from = output->at;
      order->output.clear();
    }
    order->state = Order::State::running;
    order->waits = false;
    order->output.append(reinterpret_cast<const char*>(output->text.data()), output->text.size());
    order->from += shorten(order->output);
    return order;
  }
  if (const auto ended = kapb::decode<CommandEnded>(message)) {
    auto* const order = find(ended->id);
    if (order != nullptr) {
      order->state = toState(ended->how);
      order->code = ended->code;
      order->why = ended->why;
      order->overAt = now;
      order->waits = false;
    }
    return order;
  }
  if (const auto waits = kapb::decode<CommandWaits>(message)) {
    auto* const order = find(waits->id);
    if (order != nullptr) {
      order->waits = true;
    }
    return order;
  }
  return nullptr;
}

} // namespace session
