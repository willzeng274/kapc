#include "node.hpp"

#include <algorithm>
#include <atomic>
#include <set>
#include <stdexcept>

namespace app {
namespace {

using namespace std::chrono_literals;
using net::Clock;
using net::Time;

// A computer answers look at once. After two that it missed it is gone.
constexpr auto kNearbyFor = 25s;
// After a lost connection. Often enough that nobody waits for it.
constexpr auto kCallAgainAfter = 2s;
// Someone who was allowed to use this computer can come back after a lost
// connection, without asking again.
constexpr auto kAllowedFor = 5min;
// Numbers like the delay change all the time. This is as fast as anyone reads.
constexpr auto kPublishEvery = 500ms;
constexpr std::size_t kMostAddresses = 8;

net::Endpoint open(const std::uint16_t port, const Settings& settings) {
  auto socket = net::Socket::open(port);
  if (!socket) {
    throw std::runtime_error{"port " + std::to_string(port) + " is used by another program"};
  }
  return net::Endpoint{std::move(*socket), net::keyPairFrom(settings.secret)};
}

} // namespace

// Tasks for the thread. Lives on while a name is still being looked up.
struct Node::Inbox {
  std::mutex mutex;
  std::vector<std::function<void()>> tasks;
  std::function<void()> wake; // Empty once the node is gone.
  std::atomic<bool> stopping{};

  void post(std::function<void()> task) {
    const std::lock_guard lock{mutex};
    if (wake) {
      tasks.push_back(std::move(task));
      wake();
    }
  }
};

// A connection, from the first message on.
struct Node::Peer {
  Peer(const net::Connected& connected, const bool known)
      : id{connected.id}, key{connected.other}, address{net::toString(connected.address)},
        meeting{connected.weCalled, known, connected.transcript} {}

  net::LinkId id;
  net::Key key;
  std::string address;
  session::Meeting meeting;
  std::unique_ptr<session::Session> session;
  std::optional<Use> applied;
  std::shared_ptr<const desktop::Pointer> pointer;
};

// All addresses of one computer at once. The first that answers wins.
struct Node::Call {
  std::string name;
  std::optional<net::Key> key;
  std::set<net::LinkId> links;
  int lookingUp{};
};

Node::Node(Settings settings, Parts parts)
    : parts_{std::move(parts)}, endpoint_{open(parts_.port, settings)},
      inbox_{std::make_shared<Inbox>()}, settings_{std::move(settings)}, settingsView_{settings_} {
  endpoint_.beFoundAs(settings_.name);
  inbox_->wake = [this] { endpoint_.wake(); };
  thread_ = std::thread{[this] { run(); }};
}

Node::~Node() {
  inbox_->stopping = true;
  {
    const std::lock_guard lock{inbox_->mutex};
    inbox_->wake();
    inbox_->wake = nullptr;
  }
  thread_.join();
}

// ---- from any thread ----

void Node::post(std::function<void()> task) {
  inbox_->post(std::move(task));
}

std::vector<Computer> Node::computers() const {
  const std::lock_guard lock{mutex_};
  return view_;
}

Settings Node::settings() const {
  const std::lock_guard lock{mutex_};
  return settingsView_;
}

void Node::changeSettings(std::function<void(Settings&)> change) {
  post([this, change = std::move(change)] {
    const auto secret = settings_.secret;
    change(settings_);
    settings_.secret = secret;
    endpoint_.beFoundAs(settings_.name);
    parts_.onSettings(settings_);
    changed_ = true;
  });
}

void Node::look() {
  post([this] { endpoint_.look(parts_.portOfOthers); });
}

void Node::call(const std::string& host) {
  post([this, host] { callHosts(host, std::nullopt, {host}); });
}

void Node::call(const net::Key& key) {
  post([this, key] {
    if (find(key) != nullptr ||
        std::ranges::any_of(calls_, [&](const auto& call) { return call->key == key; })) {
      return;
    }
    const auto* const known = settings_.find(key);
    const auto found = found_.find(key);
    const auto name = known != nullptr        ? known->name
                      : found != found_.end() ? found->second.name
                                              : std::string{};
    callHosts(name, key, known == nullptr ? std::vector<std::string>{} : known->addresses);
    if (found != found_.end()) {
      callAddresses(*calls_.back(), {found->second.address});
    }
  });
}

void Node::hangUp(const net::Key& key) {
  post([this, key] {
    uses_.erase(key);
    callAgainAt_.erase(key);
    allowedUntil_.erase(key);
    for (const auto& call : calls_) {
      if (call->key == key || (!call->key && key == net::Key{})) {
        std::ranges::for_each(call->links, [&](const auto id) { endpoint_.close(id); });
      }
    }
    std::erase_if(calls_, [&](const auto& call) {
      return call->key == key || (!call->key && key == net::Key{});
    });
    if (const auto* const peer = find(key)) {
      drop(peer->id);
    }
    changed_ = true;
  });
}

void Node::enter(const net::Key& key, const std::string& code) {
  post([this, key, code] {
    if (auto* const peer = find(key); peer != nullptr && endpoint_.link(peer->id) != nullptr) {
      peer->meeting.enter(code, *endpoint_.link(peer->id));
      progress(*peer);
    }
  });
}

void Node::approve(const net::Key& key) {
  post([this, key] {
    if (auto* const peer = find(key); peer != nullptr && endpoint_.link(peer->id) != nullptr) {
      peer->meeting.approve(*endpoint_.link(peer->id));
      progress(*peer);
    }
  });
}

void Node::use(const net::Key& key, const Use& use) {
  post([this, key, use] {
    uses_[key] = use;
    if (auto* const peer = find(key); peer != nullptr && peer->session) {
      applyUse(*peer);
    }
    callAgainAt_[key] = Clock::now();
    changed_ = true;
  });
}

void Node::stopUsing(const net::Key& key) {
  post([this, key] {
    uses_.erase(key);
    callAgainAt_.erase(key);
    auto* const peer = find(key);
    auto* const link = peer == nullptr ? nullptr : endpoint_.link(peer->id);
    if (link != nullptr && peer->session && peer->applied) {
      peer->session->controller().stop(*link);
      peer->session->viewer().stop(*link);
      peer->session->sound().listen(false, *link);
      peer->session->sound().speak(false);
      peer->applied.reset();
    }
    changed_ = true;
  });
}

void Node::answer(const net::Key& key, const bool allowed) {
  if (!allowed) {
    post([this, key] { allowedUntil_.erase(key); });
  }
  act(key, [allowed](auto& session, auto& link) { session.answer(allowed, link); });
}

void Node::act(const net::Key& key, Act act) {
  post([this, key, act = std::move(act)] {
    auto* const peer = find(key);
    auto* const link = peer == nullptr ? nullptr : endpoint_.link(peer->id);
    if (link != nullptr && peer->session) {
      act(*peer->session, *link);
      changed_ = true;
    }
  });
}

void Node::setScreens(std::vector<video::Screen> screens) {
  post([this, screens = std::move(screens)] {
    screens_ = screens;
    for (const auto& [id, peer] : peers_) {
      if (auto* const link = endpoint_.link(id); link != nullptr && peer->session) {
        peer->session->setScreens(screens_, *link);
      }
    }
  });
}

void Node::sendCopied(clipboard::Content content) {
  post([this, content = std::move(content)] {
    for (const auto& [id, peer] : peers_) {
      auto* const link = endpoint_.link(id);
      if (link != nullptr && peer->session && settings_.clipboard &&
          (peer->applied || peer->session->theirs() == session::Access::allowed)) {
        session::ClipboardShare::send(content, *link);
      }
    }
  });
}

// ---- on the thread ----

void Node::run() {
  while (!inbox_->stopping) {
    std::vector<std::function<void()>> tasks;
    {
      const std::lock_guard lock{inbox_->mutex};
      tasks = std::exchange(inbox_->tasks, {});
    }
    for (const auto& task : tasks) {
      task();
    }
    const auto now = Clock::now();
    callAgain(now);
    std::erase_if(calls_, [&](const auto& call) {
      if (!call->links.empty() || call->lookingUp > 0) {
        return false;
      }
      // Someone who waits to use it knows that it goes on trying.
      if (!call->key || !uses_.contains(*call->key)) {
        parts_.onFailed(call->name);
      }
      changed_ = true;
      return true;
    });
    auto until = now + kPublishEvery;
    for (const auto& [id, peer] : peers_) {
      auto* const link = endpoint_.link(id);
      if (link != nullptr && peer->session) {
        until = std::min(until, peer->session->update(*link, now));
      }
    }
    publish(now);
    // Without connections nothing changes by itself.
    if (peers_.empty() && calls_.empty() && callAgainAt_.empty() && !changed_) {
      until = now + 1h;
    }
    if (auto event = endpoint_.run(until)) {
      handle(*event, Clock::now());
    }
  }
  for (const auto& [id, peer] : peers_) {
    endpoint_.close(id);
  }
  static_cast<void>(endpoint_.run(Clock::now())); // Says goodbye.
}

Node::Peer* Node::find(const net::Key& key) {
  // The newest, if the other computer called again before it noticed the loss.
  Peer* found = nullptr;
  for (const auto& [id, peer] : peers_) {
    if (peer->key == key && (found == nullptr || peer->session)) {
      found = peer.get();
    }
  }
  return found;
}

void Node::drop(const net::LinkId id) {
  endpoint_.close(id);
  peers_.erase(id);
}

void Node::handle(net::EndpointEvent& event, const Time now) {
  if (const auto* const connected = std::get_if<net::Connected>(&event)) {
    onConnected(*connected);
  } else if (const auto* const closed = std::get_if<net::Closed>(&event)) {
    onClosed(closed->id, now);
  } else if (const auto* const found = std::get_if<net::Found>(&event)) {
    onFound(*found, now);
  } else if (const auto* const received = std::get_if<net::Received>(&event)) {
    const auto peer = peers_.find(received->id);
    auto* const link = endpoint_.link(received->id);
    if (peer == peers_.end() || link == nullptr) {
      return;
    }
    if (!peer->second->session) {
      if (const auto* const message = std::get_if<net::MessageReceived>(&received->event)) {
        peer->second->meeting.on(message->message, *link);
        progress(*peer->second);
      }
      return;
    }
    auto& session = *peer->second->session;
    session.on(received->event, *link, now);
    if (session.theirs() == session::Access::asked) {
      const auto* const known = settings_.find(peer->second->key);
      const auto until = allowedUntil_.find(peer->second->key);
      if ((known != nullptr && known->withoutAsking) ||
          (until != allowedUntil_.end() && now < until->second)) {
        session.answer(true, *link);
      }
      changed_ = true;
    }
    if (session.ours() == session::Access::allowed) {
      applyUse(*peer->second);
    }
    if (auto content = session.copied(); content && settings_.clipboard) {
      parts_.onCopied(std::move(*content));
    }
    if (const auto* const message = std::get_if<net::MessageReceived>(&received->event)) {
      changed_ |= message->stream == net::Stream::control;
    }
  }
}

void Node::onConnected(const net::Connected& connected) {
  if (connected.weCalled) {
    const auto call = std::ranges::find_if(
        calls_, [&](const auto& candidate) { return candidate->links.contains(connected.id); });
    // Too late, or another computer has this address now.
    if (call == calls_.end() || ((*call)->key && *(*call)->key != connected.other)) {
      endpoint_.close(connected.id);
      return;
    }
    for (const auto id : (*call)->links) {
      if (id != connected.id) {
        endpoint_.close(id);
      }
    }
    calls_.erase(call);
  }
  auto* const link = endpoint_.link(connected.id);
  if (link == nullptr) {
    return;
  }
  auto peer = std::make_unique<Peer>(connected, settings_.find(connected.other) != nullptr);
  peer->meeting.start(settings_.name, *link);
  peers_[connected.id] = std::move(peer);
  changed_ = true;
}

void Node::onClosed(const net::LinkId id, const Time now) {
  for (const auto& call : calls_) {
    call->links.erase(id);
  }
  if (const auto peer = peers_.find(id); peer != peers_.end()) {
    remember(*peer->second);
    if (uses_.contains(peer->second->key)) {
      callAgainAt_[peer->second->key] = now;
    }
    peers_.erase(peer);
  }
  changed_ = true;
}

// What goes on when the same computer is back.
void Node::remember(const Peer& peer) {
  if (!peer.session) {
    return;
  }
  said_[peer.key] = peer.session->said();
  if (peer.session->theirs() == session::Access::allowed) {
    allowedUntil_[peer.key] = Clock::now() + kAllowedFor;
  }
}

void Node::onFound(const net::Found& found, const Time now) {
  found_[found.key] = {.name = found.name, .address = found.address, .at = now};
  changed_ = true;
}

void Node::callHosts(const std::string& name, const std::optional<net::Key>& key,
                     const std::vector<std::string>& hosts) {
  calls_.push_back(std::make_unique<Call>(Call{.name = name, .key = key, .links = {}}));
  auto* const call = calls_.back().get();
  call->lookingUp = static_cast<int>(hosts.size());
  changed_ = true;
  for (const auto& host : hosts) {
    // This can take long, so nobody waits for it.
    std::thread{[this, inbox = inbox_, call, host, port = parts_.portOfOthers] {
      const auto addresses = net::lookUp(host, port);
      inbox->post([this, call, addresses] {
        const auto found = std::ranges::find(calls_, call, &std::unique_ptr<Call>::get);
        if (found != calls_.end()) {
          --call->lookingUp;
          callAddresses(*call, addresses);
        }
      });
    }}.detach();
  }
}

void Node::callAddresses(Call& call, const std::vector<net::Address>& addresses) {
  for (const auto& address : addresses) {
    if (call.links.size() < kMostAddresses) {
      call.links.insert(endpoint_.call(address));
    }
  }
  changed_ = true;
}

void Node::progress(Peer& peer) {
  changed_ = true;
  if (peer.meeting.stage() == session::Meeting::Stage::failed) {
    parts_.onFailed(peer.meeting.name());
    return drop(peer.id);
  }
  if (peer.meeting.stage() == session::Meeting::Stage::done && !peer.session) {
    startSession(peer);
  }
}

void Node::startSession(Peer& peer) {
  // An older connection to the same computer is of no use any more.
  std::vector<net::LinkId> older;
  for (const auto& [id, other] : peers_) {
    if (other.get() != &peer && other->key == peer.key) {
      older.push_back(id);
      remember(*other);
    }
  }
  std::ranges::for_each(older, [&](const auto id) { drop(id); });

  auto* known = settings_.find(peer.key);
  if (known == nullptr) {
    settings_.known.push_back({.key = peer.key, .name = peer.meeting.name(), .addresses = {}});
    known = &settings_.known.back();
  }
  // Without the port, and without [] around IPv6.
  auto host = peer.address.substr(0, peer.address.rfind(':'));
  if (host.starts_with('[')) {
    host = host.substr(1, host.size() - 2);
  }
  // One that only works on one network interface has to be found again each time.
  if (!host.starts_with("fe80:")) {
    std::erase(known->addresses, host);
    known->addresses.insert(known->addresses.begin(), host);
    known->addresses.resize(std::min(known->addresses.size(), kMostAddresses));
  }
  parts_.onSettings(settings_);

  auto parts = parts_.session();
  parts.said = std::exchange(said_[peer.key], {});
  parts.wake = [this] { endpoint_.wake(); };
  parts.onPicture = [this, key = peer.key](video::Picture picture) {
    parts_.onPicture(key, std::move(picture));
  };
  peer.session = std::make_unique<session::Session>(parts);
  if (auto* const link = endpoint_.link(peer.id)) {
    peer.session->setScreens(screens_, *link);
    applyUse(peer);
  }
}

void Node::applyUse(Peer& peer) {
  const auto use = uses_.find(peer.key);
  auto* const link = endpoint_.link(peer.id);
  if (use == uses_.end() || link == nullptr) {
    return;
  }
  auto& session = *peer.session;
  if (session.ours() == session::Access::none) {
    return session.askToUse(*link);
  }
  if (session.ours() != session::Access::allowed || session.viewer().screens().empty()) {
    return;
  }
  const auto& wanted = use->second;
  const auto before = peer.applied;
  const auto& screens = session.viewer().screens();
  const auto exists = [&](const std::uint32_t id) {
    return std::ranges::find(screens, id, &video::Screen::id) != screens.end();
  };
  const auto screen = wanted.screen && exists(*wanted.screen) ? *wanted.screen : screens.front().id;
  const double most = settings_.mostMbps * 1e6 / 8;
  const bool changes = !before || before->screen != screen || before->watch != wanted.watch;
  if (changes && wanted.watch) {
    session.viewer().watch(screen, most, *link);
  } else if (changes) {
    session.viewer().stop(*link);
  }
  if (!before || before->control != wanted.control) {
    wanted.control ? session.controller().take(*link) : session.controller().stop(*link);
  }
  if (!before || before->listen != wanted.listen) {
    session.sound().listen(wanted.listen, *link);
  }
  if (!before || before->speak != wanted.speak) {
    session.sound().speak(wanted.speak);
  }
  peer.applied = wanted;
  peer.applied->screen = screen;
}

void Node::callAgain(const Time now) {
  for (auto& [key, at] : callAgainAt_) {
    if (now >= at) {
      at = now + kCallAgainAfter;
      if (find(key) == nullptr) {
        endpoint_.look(parts_.portOfOthers); // It may have another address now.
        call(key);
      }
    }
  }
  std::erase_if(callAgainAt_, [&](const auto& entry) {
    const auto* const peer = find(entry.first);
    return peer != nullptr && peer->session;
  });
}

std::vector<Computer> Node::describe() {
  const auto now = Clock::now();
  std::vector<Computer> result;
  const auto add = [&](const net::Key& key, const std::string& name) -> Computer& {
    const auto found = std::ranges::find(result, key, &Computer::key);
    if (found != result.end() && key != net::Key{}) {
      return *found;
    }
    return result.emplace_back(Computer{.key = key, .name = name});
  };
  for (const auto& known : settings_.known) {
    auto& computer = add(known.key, known.name);
    computer.known = true;
    computer.withoutAsking = known.withoutAsking;
    computer.addresses = known.addresses;
    computer.isUsed = uses_.contains(known.key);
  }
  for (const auto& [key, found] : found_) {
    if (now - found.at < kNearbyFor) {
      add(key, found.name).nearby = true;
    }
  }
  for (const auto& call : calls_) {
    add(call->key.value_or(net::Key{}), call->name).stage = Stage::calling;
  }
  for (const auto& [id, peer] : peers_) {
    if (find(peer->key) != peer.get()) {
      continue;
    }
    auto& computer = add(peer->key, peer->meeting.name());
    if (!peer->session) {
      using Meeting = session::Meeting::Stage;
      const auto stage = peer->meeting.stage();
      computer.stage = stage == Meeting::typeCode     ? Stage::typeCode
                       : stage == Meeting::showCode   ? Stage::showCode
                       : peer->meeting.code().empty() ? Stage::calling
                                                      : Stage::waiting;
      if (stage == Meeting::showCode) {
        computer.code = peer->meeting.code();
      }
      continue;
    }
    auto& session = *peer->session;
    computer.stage = Stage::connected;
    computer.ours = session.ours();
    computer.theirs = session.theirs();
    computer.controlsUs = session.isControlled();
    computer.screens = session.viewer().screens();
    computer.watched = peer->applied ? peer->applied->screen.value_or(0) : 0;
    computer.mayControl = session.controller().allowed();
    if (const auto& pointer = session.controller().pointer();
        pointer && (!peer->pointer || *peer->pointer != *pointer)) {
      peer->pointer = std::make_shared<const desktop::Pointer>(*pointer);
    }
    computer.pointer = peer->pointer;
    computer.said = session.said();
    computer.files = session.files().files();
    computer.delay = session.viewer().delay();
    if (const auto* const link = endpoint_.link(id)) {
      const auto statistics = link->statistics();
      computer.roundTrip = statistics.roundTrip;
      computer.megabits = statistics.bytesPerSecond * 8 / 1e6;
    }
  }
  return result;
}

void Node::publish(const Time now) {
  if (!changed_ && (peers_.empty() || now - published_ < kPublishEvery)) {
    return;
  }
  changed_ = false;
  published_ = now;
  auto computers = describe();
  {
    const std::lock_guard lock{mutex_};
    view_ = std::move(computers);
    settingsView_ = settings_;
  }
  parts_.onChange();
}

} // namespace app
