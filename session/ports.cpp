#include <session/ports.hpp>

#include "send.hpp"

#include <algorithm>

namespace session {
namespace {

using net::Loopback;

// What may be on its way for one connection. More would only wait somewhere, and make the
// others wait too.
constexpr std::size_t kWindow = 256 * 1024;
constexpr std::size_t kMostConnections = 128; // A page opens some dozens.
constexpr std::size_t kMostPorts = 16;        // Each was allowed by someone.
// The ones before that belong to the system.
constexpr std::uint16_t kFirstPort = 1024;
constexpr std::size_t kLongestWhat = 200;         // Someone reads it before they allow it.
constexpr std::chrono::seconds kShortestIdle{10}; // Less closes it between two uses.

} // namespace

// ---- both ----

net::Loopback& Pipes::loopback() {
  if (!loopback_) {
    loopback_ = std::make_unique<Loopback>(wake_);
  }
  return *loopback_;
}

void Pipes::begin(const Loopback::Id id, const std::uint16_t port) {
  ports_[id] = port;
  loopback().mayRead(id, kWindow);
}

std::size_t Pipes::count(const std::uint16_t port) const {
  return static_cast<std::size_t>(
      std::ranges::count_if(ports_, [&](const auto& each) { return each.second == port; }));
}

void Pipes::drop(const std::optional<std::uint16_t> port, net::Link* const link) {
  std::erase_if(ports_, [&](const auto& each) {
    if (port && each.second != *port) {
      return false;
    }
    loopback().drop(each.first);
    if (link != nullptr) {
      send(PortGone{.id = each.first, .ours = hasPorts_}, net::Stream::bulk, *link);
    }
    return true;
  });
}

bool Pipes::on(const net::ByteView message) {
  if (const auto data = kapb::decode<PortData>(message); data && data->ours != hasPorts_) {
    if (has(data->id)) {
      loopback().write(data->id, {data->data.begin(), data->data.end()});
    }
    return true;
  }
  if (const auto read = kapb::decode<PortRead>(message); read && read->ours != hasPorts_) {
    if (has(read->id)) {
      loopback().mayRead(read->id, std::min<std::size_t>(read->more, kWindow));
    }
    return true;
  }
  if (const auto end = kapb::decode<PortEnd>(message); end && end->ours != hasPorts_) {
    if (has(end->id)) {
      loopback().end(end->id);
    }
    return true;
  }
  if (const auto gone = kapb::decode<PortGone>(message); gone && gone->ours != hasPorts_) {
    if (ports_.erase(gone->id) > 0) {
      loopback().leave(gone->id); // What arrived before still reaches the program.
    }
    return true;
  }
  return false;
}

void Pipes::update(net::Link& link, const std::function<bool(std::uint16_t port)>& mayCome) {
  if (!loopback_) {
    return;
  }
  constexpr auto kStream = net::Stream::bulk;
  for (auto& event : loopback_->takeEvents()) {
    if (event.what == Loopback::Event::What::came) {
      if (mayCome(event.port)) {
        begin(event.id, event.port); // Before what it says, which may follow at once.
        send(PortConnect{.id = event.id, .port = event.port}, kStream, link);
      } else {
        loopback_->drop(event.id);
      }
      continue;
    }
    if (!ports_.contains(event.id)) {
      continue;
    }
    switch (event.what) {
    case Loopback::Event::What::came:
      break;
    case Loopback::Event::What::arrived:
      send(PortData{.id = event.id, .ours = hasPorts_, .data = event.data}, kStream, link);
      break;
    case Loopback::Event::What::written:
      send(PortRead{.id = event.id,
                    .ours = hasPorts_,
                    .more = static_cast<std::uint32_t>(event.size)},
           kStream, link);
      break;
    case Loopback::Event::What::ended:
      send(PortEnd{.id = event.id, .ours = hasPorts_}, kStream, link);
      break;
    case Loopback::Event::What::gone:
      ports_.erase(event.id);
      send(PortGone{.id = event.id, .ours = hasPorts_}, kStream, link);
      break;
    }
  }
}

// ---- where the port is ----

void PortHost::begin(const std::uint16_t number, Port& port, const net::Time now) {
  port.state = pipes_.loopback().listen(number) ? State::open : State::taken;
  port.usedAt = now;
  port.isTold = false;
  if (port.state == State::open) {
    opened_.push_back(number);
  }
}

void PortHost::allow(const std::vector<std::uint16_t>& ports) {
  allowed_ = {ports.begin(), ports.end()};
  for (auto& [number, port] : ports_) {
    if (port.state == State::waits && allowed_.contains(number)) {
      begin(number, port, now_);
    } else if (port.state == State::open && !allowed_.contains(number)) {
      pipes_.loopback().stopListening(number);
      pipes_.drop(number, nullptr);
      port.state = State::refused;
      port.isTold = false;
    }
  }
}

std::optional<PortHost::Wanted> PortHost::waiting() const {
  const auto found = std::ranges::find_if(
      ports_, [](const auto& each) { return each.second.state == State::waits; });
  return found == ports_.end() ? std::nullopt
                               : std::optional{Wanted{found->first, found->second.what}};
}

void PortHost::refuse() {
  for (auto& [number, port] : ports_) {
    if (port.state == State::waits) {
      port.state = State::refused;
      port.isTold = false;
    }
  }
}

std::vector<std::uint16_t> PortHost::open() const {
  std::vector<std::uint16_t> result;
  for (const auto& [number, port] : ports_) {
    if (port.state == State::open) {
      result.push_back(number);
    }
  }
  return result;
}

void PortHost::close() {
  if (!pipes_.isUsed()) {
    ports_.clear();
    return;
  }
  for (const auto& [number, port] : ports_) {
    pipes_.loopback().stopListening(number);
  }
  pipes_.drop(std::nullopt, nullptr);
  ports_.clear();
}

bool PortHost::on(const net::ByteView message, const net::Time now) {
  now_ = now;
  if (const auto open = kapb::decode<OpenPort>(message)) {
    if (open->port < kFirstPort || (ports_.size() >= kMostPorts && !ports_.contains(open->port))) {
      return true;
    }
    auto& port = ports_[open->port];
    port.what = open->what;
    port.idle = std::max(std::chrono::seconds{open->idle}, kShortestIdle);
    port.isTold = false;
    if (port.state != State::open) {
      port.state = State::waits;
      if (allowed_.contains(open->port)) {
        begin(open->port, port, now);
      }
    }
    return true;
  }
  if (const auto close = kapb::decode<ClosePort>(message)) {
    if (const auto found = ports_.find(close->port); found != ports_.end()) {
      if (found->second.state == State::open) {
        pipes_.loopback().stopListening(close->port);
        pipes_.drop(close->port, nullptr);
      }
      found->second.state = State::closed;
      found->second.isTold = false;
    }
    return true;
  }
  return pipes_.on(message);
}

net::Time PortHost::update(net::Link& link, const net::Time now) {
  now_ = now;
  auto next = net::Time::max();
  pipes_.update(link, [&](const std::uint16_t number) {
    const auto port = ports_.find(number);
    return port != ports_.end() && port->second.state == State::open &&
           pipes_.count(number) < kMostConnections;
  });
  for (auto& [number, port] : ports_) {
    if (port.state == State::open) {
      if (pipes_.count(number) > 0) {
        port.usedAt = now;
      } else if (now - port.usedAt >= port.idle) {
        pipes_.loopback().stopListening(number);
        port.state = State::closed;
        port.isTold = false;
      }
      if (port.state == State::open) {
        next = std::min(next, port.usedAt + port.idle);
      }
    }
    if (!port.isTold) {
      port.isTold = true;
      constexpr PortIs kStates[]{PortIs::waits, PortIs::open, PortIs::refused, PortIs::taken,
                                 PortIs::closed};
      send(PortState{.port = number, .state = kStates[static_cast<std::size_t>(port.state)]},
           net::Stream::control, link);
    }
  }
  std::erase_if(ports_, [](const auto& each) { return each.second.state > State::open; });
  return next;
}

// ---- where it leads ----

void PortGuest::ask(const std::uint16_t number, const Port& port, net::Link& link) {
  send(OpenPort{.port = number,
                .what = port.what.substr(0, kLongestWhat),
                .idle = static_cast<std::uint32_t>(port.idle.count())},
       net::Stream::control, link);
}

void PortGuest::open(const std::uint16_t number, const Port& port, net::Link* const link) {
  ports_[number] = port;
  ports_[number].state = State::asked;
  if (link != nullptr) {
    ask(number, port, *link);
  }
}

void PortGuest::close(const std::uint16_t number, net::Link* const link) {
  if (ports_.erase(number) > 0 && link != nullptr) {
    pipes_.drop(number, link);
    send(ClosePort{.port = number}, net::Stream::control, *link);
  }
}

void PortGuest::reconnect(net::Link& link) {
  if (pipes_.isUsed()) {
    pipes_.drop(std::nullopt, nullptr);
  }
  for (const auto& [number, port] : ports_) {
    if (port.state <= State::open) {
      ask(number, port, link);
    }
  }
}

PortGuest::Heard PortGuest::on(const net::ByteView message, net::Link& link) {
  if (const auto told = kapb::decode<PortState>(message)) {
    const auto found = ports_.find(told->port);
    if (found == ports_.end()) {
      return {.isOurs = true};
    }
    switch (told->state) {
    case PortIs::waits:
      found->second.state = State::waits;
      break;
    case PortIs::open:
      found->second.state = State::open;
      break;
    case PortIs::refused:
      found->second.state = State::refused;
      break;
    case PortIs::taken:
      found->second.state = State::taken;
      break;
    case PortIs::closed:
      found->second.state = State::closed;
      break;
    }
    if (found->second.state > State::open && pipes_.isUsed()) {
      pipes_.drop(told->port, nullptr); // They are gone there.
    }
    return {.isOurs = true, .isNews = true};
  }
  if (const auto connect = kapb::decode<PortConnect>(message)) {
    // Only to what was offered, whatever the other computer says.
    const auto found = ports_.find(connect->port);
    if (pipes_.has(connect->id)) {
      return {.isOurs = true}; // Each only comes once.
    }
    if (found == ports_.end() || found->second.state > State::open ||
        pipes_.count(connect->port) >= kMostConnections) {
      send(PortGone{.id = connect->id, .ours = false}, net::Stream::bulk, link);
    } else {
      pipes_.loopback().connect(connect->id, found->second.target);
      pipes_.begin(connect->id, connect->port);
    }
    return {.isOurs = true};
  }
  return {.isOurs = pipes_.on(message)};
}

void PortGuest::update(net::Link& link) {
  pipes_.update(link, [](const auto) { return false; }); // It listens to none.
}

} // namespace session
