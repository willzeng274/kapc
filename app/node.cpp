#include "node.hpp"

#include <journal/journal.hpp>
#include <net/relay_wire.hpp>
#include <net/tailnet_wire.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace app {
namespace {

using namespace std::chrono_literals;
using net::Clock;
using net::Time;
using Meet = session::Meeting::Stage;

// Find neighbours within two seconds of local network access being granted.
// Tolerate two missed replies before removing one from the list.
constexpr auto kLookEvery = 2s;
constexpr auto kNearbyFor = 3 * kLookEvery;
// How often to call a computer that is away. Often enough that nobody waits who
// uses it, and otherwise not worth any energy. It calls too when it is back.
constexpr auto kCallUsedAfter = 2s;
constexpr auto kCallAfter = 30s;
// Someone who was allowed to use this computer can come back after a lost
// connection, without asking again.
constexpr auto kAllowedFor = 5min;
// No screen shows more changes than this.
constexpr auto kPublishAtMostEvery = 16ms;
// Numbers like the delay change all the time. This is as fast as anyone reads.
constexpr auto kPublishEvery = 500ms;
// Nobody watches those of a connection that is not used.
constexpr auto kPublishIdleEvery = 5s;
constexpr std::size_t kMostAddresses = 8; // More than a computer has networks.
// What routers and servers answer. Both computers should know it at about the same time.
constexpr auto kLookOutsideEvery = 100ms;

video::Size toSize(const Quality quality) {
  switch (quality) {
  case Quality::saver:
    return {1280, 720};
  case Quality::balanced:
    return {1920, 1080};
  case Quality::high:
    return {2560, 1440};
  case Quality::maximum:
    return {3840, 2160};
  }
  return {};
}

// 4 Mbps, which is less than two gigabytes in an hour.
constexpr std::uint32_t kSaverBytes = 4'000'000 / 8;

session::Wish toWish(const std::uint32_t screen, const Stream& stream, const session::Prefer prefer,
                     const bool drawsPointer) {
  return {.screen = screen,
          .quality = {.largest = toSize(stream.quality),
                      .perSecond = stream.perSecond,
                      .leastPerSecond = stream.leastPerSecond},
          .prefer = prefer,
          .mostBytes = stream.quality == Quality::saver ? kSaverBytes : 0,
          .drawsPointer = drawsPointer};
}

std::string hostOf(const net::Address& address) {
  return net::split(net::toString(address)).host;
}

Path pathTo(const net::Address& address) {
  if (net::isAtRelay(address)) {
    return Path::relay;
  }
  // What Tailscale receives without a network interface comes from this computer.
  if (net::isInTailnet(address) || net::isLoopback(address)) {
    return Path::tailscale;
  }
  return net::isPrivate(address) ? Path::local : Path::direct;
}

} // namespace

std::string_view nameOf(const Path path) {
  switch (path) {
  case Path::local:
    return "local";
  case Path::direct:
    return "direct";
  case Path::tailscale:
    return "tailscale";
  case Path::relay:
    return "relay";
  }
  return "unknown";
}

std::string idOf(const net::Key& key) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  constexpr std::size_t kBytes = 4; // Enough to tell a few computers apart in the journal.
  std::string id;
  for (std::size_t at = 0; at < kBytes; ++at) {
    const auto byte = std::to_integer<unsigned>(key[at]);
    id += kDigits[byte >> 4];
    id += kDigits[byte & 0xF];
  }
  return id;
}

// Nothing until it said so.
std::optional<Kind> kindOf(const session::Session& session) {
  const auto& about = session.about();
  if (session.isProgram()) {
    return Kind::agent;
  }
  if (!about) {
    return std::nullopt;
  }
  const auto& system = about->status.system;
  if (system.empty()) { // A computer says it a moment later, and older apps on phones never do.
    return about->screen == session::Allows::notTheSystem ? std::optional{Kind::remote}
                                                          : std::nullopt;
  }
  if (!system.starts_with("iOS") && !system.starts_with("iPadOS")) {
    return Kind::computer;
  }
  // The app on a phone can never show its screen. A computer that shares the phone can.
  return about->screen == session::Allows::yes ? Kind::phone : Kind::remote;
}

// What someone who may share this computer said about a new one.
struct Introduced {
  net::Key by{};
  session::May may{};
  std::chrono::system_clock::time_point until{};
};

// A connection, from the first message on.
struct Node::Peer {
  Peer(const net::Connected& connected, const session::Meeting::Call call, const bool known)
      : id{connected.id}, key{connected.other}, address{connected.address},
        weCalled{connected.weCalled}, meeting{call, known, connected.transcript} {}

  net::LinkId id;
  net::Key key;
  net::Address address;
  bool weCalled;
  session::Meeting meeting;
  bool wasInvited{}; // By either of the two.
  bool isNewHost{};  // It invited us, just now.
  std::optional<Introduced> introduced{};
  std::vector<std::string> hosts{}; // Of the invitation.
  std::optional<std::vector<net::Address>> toldReach{};
  std::vector<net::Address> reach{}; // Where it said it can be reached.
  std::unique_ptr<session::Session> session;
  // What the other computer was told about how we use it.
  struct Applied {
    session::Wish wish{};
    bool watch{};
    bool paused{};
    bool control{};
    bool listen{};
    bool speak{};
  };
  Applied applied;
  std::shared_ptr<const desktop::Pointer> pointer;
  TroubleWatch trouble;
  Trouble noted;
  // As it was at the last note.
  struct {
    bool wasUsed{};
    Time since{};
    std::chrono::microseconds roundTrip{};
    std::uint64_t sent{};
    std::uint64_t lost{};
  } note;
  Time since{};
  std::vector<std::pair<std::uint32_t, OnSettled>> settling;
  std::map<std::uint32_t, OnAnswer> asked;
};

// All addresses of one computer at once. The first that answers wins.
struct Node::Call {
  std::string name;
  std::optional<net::Key> key;
  bool pairs{};
  std::optional<net::Key> secret{}; // Of an invitation.
  std::optional<Introduced> introduced{};
  std::set<net::LinkId> links{};
  int lookingUp{};
  std::vector<std::string> hosts{};   // As they were written.
  std::vector<net::Address> called{}; // The same one can be found in several ways.
};

Node::Node(std::unique_ptr<net::Wire> wire, Settings settings, Talks talks, Parts parts)
    : parts_{std::move(parts)}, settings_{std::move(settings)},
      own_{net::keyPairFrom(settings_.secret).open},
      endpoint_{std::move(wire), net::keyPairFrom(settings_.secret)},
      call_{own_,
            {.wake = [this] { endpoint_.wake(); },
             .linkTo = [this](const net::Key& key) { return linkTo(key); },
             .onNews = [this](const auto news, const net::Key& key) { tellNews(news, key); },
             .devices = parts_.callDevices}} {
  std::erase_if(settings_.known, [&](const Known& known) { return known.key == own_; });
  endpoint_.beFoundAs(settings_.name);
  for (auto& [key, talk] : talks) {
    chats_.emplace(key, session::Chat{std::move(talk)});
  }
  for (const auto& [key, files] : parts_.files) {
    files_.try_emplace(key, files);
    savedFiles_[key] = files;
  }
}
Node::~Node() = default;

void Node::changeSettings(const std::function<void(Settings&)>& change) {
  const auto before = settings_;
  change(settings_);
  journal::setDetailed(settings_.detailedJournal);
  settings_.secret = before.secret;
  takeFromShared(before);
  endpoint_.beFoundAs(settings_.name);
  parts_.onSettings(settings_);
  for (const auto& [id, peer] : peers_) {
    if (auto* const link = endpoint_.link(id); link != nullptr && peer->session) {
      const auto* const known = settings_.find(peer->key);
      peer->session->setMay(known == nullptr ? session::May{} : known->may, *link);
      tellAbout(*peer, *link);
      applyUse(*peer); // Some of them say how.
      followIntroduction(*peer);
    }
  }
  allowPorts();
  allowCommands();
  changed_ = true;
}

// Whoever a computer brought never keeps what was taken from that one.
void Node::takeFromShared(const Settings& before) {
  for (const auto& known : settings_.known) {
    const auto old = std::ranges::find(before.known, known.key, &Known::key);
    if (old == before.known.end() || old->may == known.may) {
      continue;
    }
    for (auto& brought : settings_.known) {
      if (brought.sharedBy != known.key) {
        continue;
      }
      for (const auto right : {&session::May::screen, &session::May::mouse, &session::May::keys,
                               &session::May::clipboard, &session::May::shell}) {
        if (old->may.*right && !(known.may.*right)) {
          brought.may.*right = false;
        }
      }
    }
  }
}

void Node::look(const bool active) {
  lookAgainAt_ = active ? endpoint_.now() + kLookEvery : Time::max();
  if (active) {
    endpoint_.look(parts_.portOfOthers);
  }
}

void Node::pair(const std::string& host) {
  callHosts(host, std::nullopt, {host}, true);
}

void Node::pair(const net::Key& key) {
  call(key, true);
}

void Node::invite(std::vector<std::string> addresses, const std::chrono::seconds time,
                  const Invited& done) {
  const auto secret = net::makeKeyPair().secret;
  invitations_[secret] = endpoint_.now() + time;
  done({.key = own_, .secret = secret, .addresses = std::move(addresses)});
}

bool Node::isExpecting() const {
  return std::ranges::any_of(invitations_,
                             [&](const auto& each) { return each.second > endpoint_.now(); }) ||
         std::ranges::any_of(settings_.known, [&](const auto& known) { return mayMeet(known); });
}

// Whoever was invited has no other way.
bool Node::mayMeet(const Known& known) const {
  return known.isGuest || (settings_.fromAnywhere && known.route == Route::either);
}

void Node::setMeetingPlace(session::MeetingPlace place) {
  if (place != meeting_) {
    meeting_ = std::move(place);
    setStatus(status_, seesScreen_, usesInput_);
    for (const auto& [id, peer] : peers_) {
      if (peer->session) {
        offer(*peer);
      }
    }
  }
}

// It may be somewhere else when it is needed, so this is stored now.
void Node::rememberMeeting(const Peer& peer) {
  auto* const known = settings_.find(peer.key);
  if (known == nullptr || !peer.session->about()) {
    return;
  }
  // Two computers only meet at the same relay.
  const auto& place = peer.session->about()->meeting;
  const auto address = place.relay == meeting_.relay ? place.address : std::string{};
  if (known->meetsAs != address) {
    known->meetsAs = address;
    parts_.onSettings(settings_);
    offer(peer);
  }
}

// Other ways are ready before they are needed, so that one that ends does not end the session, and
// the local network is used again once it works.
void Node::offer(const Peer& peer) {
  auto ways = peer.reach;
  const auto* const known = settings_.find(peer.key);
  if (known != nullptr) {
    for (const auto& written : known->addresses) {
      const auto [host, port] = net::split(written);
      if (auto address = net::toAddress(host); address && mayUse(*known, *address)) {
        address->port = port.value_or(parts_.portOfOthers);
        ways.push_back(*address);
      }
    }
  }
  if (const auto found = found_.find(peer.key);
      known != nullptr && found != found_.end() && mayUse(*known, found->second.address)) {
    ways.push_back(found->second.address);
  }
  if (known != nullptr && mayMeet(*known) && meeting_ != session::MeetingPlace{}) {
    if (const auto address = net::toAddress(known->meetsAs)) {
      ways.push_back(*address);
    }
  }
  if (!ways.empty()) {
    endpoint_.offer(peer.id, ways);
  }
}

void Node::join(const session::Invitation& invitation) {
  if (invitation.key == own_) { // It stays good for whoever it is meant for.
    parts_.onNotice({Notice::What::itself, own_});
    return;
  }
  callHosts({}, invitation.key, invitation.addresses, true);
  calls_.back()->secret = invitation.secret;
}

void Node::share(const net::Key& key, const session::Introduction& introduction) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->introduce(introduction, *link);
  }
}

void Node::bring(const net::Key& key, const session::Session::Brought& phone) {
  if (key == own_) {
    joinPhone(phone, {}, *net::toAddress("127.0.0.1"));
  } else if (auto* const link = linkTo(key)) {
    session::Session::bring(phone, *link);
  }
}

// It may do nothing here. It belongs to the computer that brought it, and goes with it.
void Node::joinPhone(const session::Session::Brought& phone, const net::Key& by,
                     const net::Address& place) {
  auto invitation = phone.invitation;
  const auto isSame = [&](const auto& call) { return call->key == invitation.key; };
  if (settings_.find(invitation.key) != nullptr || std::ranges::any_of(calls_, isSame)) {
    return;
  }
  auto nearby = place;
  nearby.port = phone.port;
  invitation.addresses.insert(invitation.addresses.begin(), net::toString(nearby));
  join(invitation);
  calls_.back()->introduced = {
      .by = by, .may = {.screen = false, .mouse = false, .keys = false, .clipboard = false}};
}

void Node::refuseShare(const net::Key& key) {
  if (linkTo(key) != nullptr) {
    find(key)->session->refuseIntroduction();
    changed_ = true;
  }
}

void Node::followIntroduction(Peer& peer) {
  const auto* const known = settings_.find(peer.key);
  auto introduction = peer.session->takeIntroduction();
  if (!introduction || known == nullptr || introduction->invitation.key == own_ ||
      settings_.find(introduction->invitation.key) != nullptr) {
    return;
  }
  const auto& own = known->may; // Nobody can give more than they have.
  const auto& may = introduction->may;
  join(introduction->invitation);
  calls_.back()->introduced = {.by = peer.key,
                               .may = {.screen = may.screen && own.screen,
                                       .mouse = may.mouse && own.mouse,
                                       .keys = may.keys && own.keys,
                                       .clipboard = may.clipboard && own.clipboard,
                                       .shell = may.shell && own.shell},
                               .until = introduction->until};
}

session::CommandHost& Node::commandsOf(const net::Key& key) {
  auto& commands = commands_[key];
  if (!commands) {
    commands = std::make_unique<session::CommandHost>(
        session::CommandHost::Parts{.start = parts_.startCommand,
                                    .wake = [this] { endpoint_.wake(); },
                                    .isFirstTime = parts_.isFirstTime});
  }
  return *commands;
}

void Node::allowCommands() {
  for (const auto& [key, commands] : commands_) {
    const auto* const known = settings_.find(key);
    commands->allow(known != nullptr && known->may.shell && !isClosed_);
    if (isClosed_) {
      commands->refuse();
    }
  }
}

void Node::updateCommands() {
  for (const auto& [key, commands] : commands_) {
    const auto before = commands->running().size();
    commands->update(linkTo(key), endpoint_.now());
    const auto* const known = settings_.find(key);
    for (const auto& command : commands->started()) {
      parts_.onNotice({Notice::What::runs, key, known == nullptr ? "" : known->name, command});
      changed_ = true;
    }
    changed_ = changed_ || commands->running().size() != before;
  }
  for (auto& [key, orders] : orders_) {
    orders.update(endpoint_.now());
  }
}

void Node::run(const net::Key& key, const session::CommandId& id, const shell::Wish& wish) {
  const auto& order = orders_[key].run(id, wish, linkTo(key));
  if (parts_.onOrder) {
    parts_.onOrder(key, order);
  }
  callAgainAt_[key] = endpoint_.now();
}

void Node::stopCommand(const net::Key& key, const session::CommandId& id) {
  if (auto* const link = linkTo(key)) {
    orders_[key].stop(id, *link);
  }
}

void Node::refuseShell(const net::Key& key) {
  if (const auto commands = commands_.find(key); commands != commands_.end()) {
    commands->second->refuse();
    changed_ = true;
  }
}

session::PortHost& Node::portsOf(const net::Key& key) {
  auto& ports = ports_[key];
  if (!ports) {
    ports = std::make_unique<session::PortHost>([this] { endpoint_.wake(); });
  }
  return *ports;
}

void Node::allowPorts() {
  for (const auto& [key, ports] : ports_) {
    const auto* const known = settings_.find(key);
    if (known == nullptr || isClosed_) {
      ports->allow({});
    } else {
      auto allowed = known->ports;
      if (const auto wanted = ports->waiting();
          settings_.phones && wanted && wanted->what == session::kWayToPhone) {
        waysToPhones_[key] = wanted->port;
        settings_.find(key)->kind = Kind::remote;
        parts_.onSettings(settings_);
      }
      if (const auto way = waysToPhones_.find(key);
          settings_.phones && way != waysToPhones_.end()) {
        allowed.push_back(way->second);
      }
      ports->allow(allowed);
    }
    if (isClosed_) {
      ports->refuse();
    }
  }
}

Time Node::updatePorts(const Time now) {
  auto next = Time::max();
  for (const auto& [key, ports] : ports_) {
    auto* const link = linkTo(key);
    if (link == nullptr) {
      ports->close();
      continue;
    }
    const auto before = ports->open();
    next = std::min(next, ports->update(*link, now));
    changed_ = changed_ || ports->open() != before;
    for (const auto port : ports->opened()) {
      const auto* const known = settings_.find(key);
      parts_.onNotice({.what = Notice::What::opened,
                       .key = key,
                       .computer = known == nullptr ? "" : known->name,
                       .port = port});
    }
  }
  for (const auto& [key, doors] : doors_) {
    if (auto* const link = linkTo(key)) {
      doors->update(*link);
    }
  }
  return next;
}

void Node::openPort(const net::Key& key, const std::uint16_t number,
                    const session::PortGuest::Port& port) {
  auto& doors = doors_[key];
  if (!doors) {
    doors = std::make_unique<session::PortGuest>([this] { endpoint_.wake(); });
  }
  doors->open(number, port, linkTo(key));
  changed_ = true;
}

void Node::closePort(const net::Key& key, const std::uint16_t number) {
  if (const auto doors = doors_.find(key); doors != doors_.end()) {
    doors->second->close(number, linkTo(key));
    changed_ = true;
  }
}

void Node::refusePort(const net::Key& key) {
  if (const auto ports = ports_.find(key); ports != ports_.end()) {
    ports->second->refuse();
    changed_ = true;
  }
}

void Node::findDirectWays() {
  using Outside = net::Wire::Outside;
  auto outside = Outside::off;
  const auto needsOne = [&](const Peer& peer) {
    const auto* const known = settings_.find(peer.key);
    return peer.session && pathTo(peer.address) == Path::relay && known != nullptr &&
           known->route == Route::either;
  };
  for (const auto& [id, peer] : peers_) {
    if (needsOne(*peer)) {
      outside = Outside::look;
    } else if (pathTo(peer->address) == Path::direct) {
      outside = std::max(outside, Outside::keep);
    }
  }
  endpoint_.setOutside(outside);
  if (outside != Outside::look) {
    return;
  }
  const auto addresses = endpoint_.outside();
  for (const auto& [id, peer] : peers_) {
    auto* const link = endpoint_.link(id);
    if (link != nullptr && needsOne(*peer) && !addresses.empty() && peer->toldReach != addresses) {
      peer->session->tellReach(addresses, *link);
      peer->toldReach = addresses;
    }
  }
}

void Node::forgetEnded() {
  const auto time = std::chrono::system_clock::now();
  std::vector<net::Key> ended;
  for (const auto& known : settings_.known) {
    if (known.until != std::chrono::system_clock::time_point{} && time >= known.until) {
      ended.push_back(known.key);
    }
  }
  std::ranges::for_each(ended, [&](const auto& key) { forget(key); });
}

bool Node::isInvited(const Peer& peer) {
  std::erase_if(invitations_,
                [now = endpoint_.now()](const auto& each) { return now >= each.second; });
  return std::erase_if(invitations_, [&](const auto& each) {
           return session::proofOf(each.first, peer.meeting.transcript()) == peer.meeting.proof();
         }) > 0;
}

void Node::cancel(const net::Key& key) {
  std::erase_if(calls_, [&](const auto& call) {
    if (!call->pairs || call->key.value_or(net::Key{}) != key) {
      return false;
    }
    std::ranges::for_each(call->links, [&](const auto id) { endpoint_.close(id); });
    return true;
  });
  if (const auto* const peer = find(key); peer != nullptr && !peer->session) {
    drop(peer->id);
  }
  changed_ = true;
}

void Node::forget(const net::Key key) {
  uses_.erase(key);
  callAgainAt_.erase(key);
  allowed_.erase(key);
  keepsInput_.erase(key);
  chats_.erase(key);
  files_[key].forget();
  saveFiles(key);
  files_.erase(key);
  commands_.erase(key); // Ends them.
  orders_.erase(key);
  ports_.erase(key);
  doors_.erase(key);
  parts_.onTalk(key, {});
  std::erase_if(settings_.known, [&](const Known& known) { return known.key == key; });
  parts_.onSettings(settings_);
  std::erase_if(peers_, [&](const auto& entry) {
    if (entry.second->key != key) {
      return false;
    }
    endpoint_.close(entry.first); // Says goodbye with what it was about to send.
    return true;
  });
  changed_ = true;
  // Whoever it brought was only here because of it.
  std::vector<net::Key> brought;
  for (const auto& known : settings_.known) {
    if (known.sharedBy == key) {
      brought.push_back(known.key);
    }
  }
  std::ranges::for_each(brought, [&](const auto& each) { forget(each); });
}

void Node::refresh(const net::Key& key) {
  if (settings_.find(key) != nullptr) {
    callAgainAt_[key] = endpoint_.now();
    if (const auto* const peer = find(key); peer != nullptr && shouldMove(*peer)) {
      call(key, false); // The connection before goes on until this one works.
    }
  }
}

void Node::enter(const net::Key& key, const std::string& code) {
  if (auto* const peer = find(key); peer != nullptr && endpoint_.link(peer->id) != nullptr) {
    peer->meeting.enter(code, *endpoint_.link(peer->id));
    progress(*peer);
  }
}

void Node::approve(const net::Key& key) {
  if (auto* const peer = find(key); peer != nullptr && endpoint_.link(peer->id) != nullptr) {
    peer->meeting.approve(*endpoint_.link(peer->id));
    progress(*peer);
  }
}

void Node::use(const net::Key& key) {
  uses_.try_emplace(key, Use{.clipboard = settings_.clipboard, .listen = settings_.sound});
  if (auto* const peer = find(key); peer != nullptr && peer->session) {
    applyUse(*peer);
  }
  callAgainAt_[key] = endpoint_.now();
  changed_ = true;
}

void Node::changeUse(const net::Key& key, const std::function<void(Use&)>& change) {
  const auto use = uses_.find(key);
  if (use == uses_.end()) {
    return;
  }
  change(use->second);
  if (auto* const peer = find(key); peer != nullptr && peer->session) {
    applyUse(*peer);
  }
  changed_ = true;
}

void Node::stopUsing(const net::Key& key) {
  uses_.erase(key);
  if (auto* const link = linkTo(key)) {
    auto& peer = *find(key);
    peer.session->stopUsing(*link);
    peer.applied = {};
  }
  changed_ = true;
}

void Node::close(const bool on) {
  journal::write("stopped_everyone", {{"on", on}});
  isClosed_ = on;
  allowCommands();
  allowPorts();
  if (on) {
    allowed_.clear();
    for (const auto& [id, peer] : peers_) {
      using session::Access;
      if (peer->session && (peer->session->theirs() == Access::allowed ||
                            peer->session->theirs() == Access::asked)) {
        answer(peer->key, false);
      }
    }
  }
  setStatus(status_, seesScreen_, usesInput_); // So that nobody tries for nothing.
  changed_ = true;
}

void Node::answer(const net::Key& key, const bool allowed) {
  if (!allowed) {
    allowed_.erase(key);
  } else if (keepsInput_.contains(key)) {
    keepInput(key, false); // Someone allowed it anew.
  }
  if (auto* const link = linkTo(key)) {
    find(key)->session->answer(allowed, *link);
    changed_ = true;
  }
}

void Node::pauseForThem(const net::Key& key, const bool on) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->pauseForThem(on, *link);
    changed_ = true;
  }
}

void Node::stopShowing(const net::Key& key) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->stopShowing(*link);
    changed_ = true;
  }
}

void Node::yield(const net::Key& key, const bool on) {
  if (linkTo(key) != nullptr) {
    find(key)->session->yield(on, endpoint_.now());
    changed_ = true;
  }
}

void Node::takeOver(const net::Key& key, const bool on) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->takeOver(on, *link);
  }
}

void Node::goOn(const net::Key& key) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->goOn(*link);
    changed_ = true;
  }
}

void Node::tellWhoWorks(const Time now) {
  std::string working;
  bool waits = false;
  for (const auto& [id, peer] : peers_) {
    if (const auto what = peer->session ? peer->session->working(now) : std::nullopt) {
      waits = peer->session->isYielding();
      working = waits || what->app.empty() ? nameOf(*peer) : nameOf(*peer) + " in " + what->app;
    }
  }
  if (working == working_ && waits == waits_) {
    return;
  }
  working_ = working;
  waits_ = waits;
  changed_ = true;
  for (const auto& [id, peer] : peers_) {
    if (auto* const link = endpoint_.link(id); link != nullptr && peer->session) {
      tellAbout(*peer, *link);
    }
  }
}

void Node::keepInput(const net::Key& key, const bool on) {
  on ? static_cast<void>(keepsInput_.insert(key)) : static_cast<void>(keepsInput_.erase(key));
  journal::write("input_kept", {{"id", idOf(key)}, {"on", on}});
  if (auto* const link = linkTo(key)) {
    auto& peer = *find(key);
    peer.session->keepInput(on, *link);
    tellAbout(peer, *link);
  }
  changed_ = true;
}

void Node::ringUp(const net::Key& key) {
  call_.ring(key, endpoint_.now());
}
void Node::answerCall(const net::Key& key, const bool joins) {
  call_.answer(key, joins, endpoint_.now());
}
void Node::leaveCall() {
  call_.leave();
}
void Node::muteInCall(const bool on) {
  call_.setMuted(on);
}
void Node::muteOther(const std::uint64_t id) {
  call_.mute(id);
}

Time Node::updateCall(const Time now) {
  call_.setName(settings_.name);
  const auto next = call_.update(now);
  auto view = call_.view();
  if (!parts_.takesCalls && view.ringing) {
    call_.answer(*view.ringing, false, now);
    view = call_.view();
  }
  if (view != callView_) {
    callView_ = std::move(view);
    changed_ = true;
    for (const auto& [id, peer] : peers_) {
      if (peer->session) {
        peer->session->sound().setInCall(call_.isWith(peer->key));
      }
    }
  }
  return next;
}

void Node::tellNews(const session::VoiceCall::News news, const net::Key& key) {
  using News = session::VoiceCall::News;
  const auto* const known = settings_.find(key);
  parts_.onNotice({news == News::declined   ? Notice::What::declinedCall
                   : news == News::noAnswer ? Notice::What::noAnswerToCall
                   : news == News::missed   ? Notice::What::missedCall
                                            : Notice::What::mutedInCall,
                   key, known == nullptr ? std::string{} : known->name});
}

void Node::keepAwake(const net::Key& key, const bool on) {
  if (auto* const link = linkTo(key)) {
    find(key)->session->askToStayAwake(on, *link);
  }
}

void Node::control(const net::Key& key, const Control& use) {
  auto* const link = linkTo(key);
  if (link != nullptr && find(key)->applied.control) {
    auto& session = *find(key)->session;
    const auto seen = [&] { return session.pointer().seen(session.controller().moves()); };
    const auto before = seen();
    use(session.controller(), *link);
    changed_ |= seen() != before; // The pointer is ours now.
  }
}

void Node::settle(const net::Key& key, const std::chrono::milliseconds calm,
                  const std::chrono::milliseconds most, OnSettled done) {
  if (auto* const link = linkTo(key)) {
    auto& peer = *find(key);
    peer.session->controller().sendMove(*link);
    const auto number = peer.session->viewer().askSettled(calm, most, *link);
    peer.settling.emplace_back(number, std::move(done));
  }
}

void Node::ask(const net::Key& key, const Ask& question, OnAnswer done) {
  if (auto* const link = linkTo(key)) {
    auto& peer = *find(key);
    peer.session->controller().sendMove(*link);
    peer.asked.emplace(question(peer.session->elements(), *link), std::move(done));
  }
}

void Node::say(const net::Key& key, std::string text) {
  auto& chat = chats_[key];
  chat.say(std::move(text), linkTo(key));
  parts_.onTalk(key, chat.talk());
  changed_ = true;
}

void Node::clearTalk(const net::Key& key) {
  chats_[key].clear();
  parts_.onTalk(key, chats_[key].talk());
  changed_ = true;
}

void Node::offerFile(const net::Key& key, const std::filesystem::path& path) {
  auto* const link = linkTo(key);
  if (link == nullptr || !files_[key].offer(path, *link)) {
    const auto* const known = settings_.find(key);
    parts_.onNotice({Notice::What::notSent, key, known == nullptr ? "" : known->name});
  }
  saveFiles(key);
  changed_ = true;
}

void Node::acceptFile(const net::Key& key, const std::uint32_t id,
                      const std::filesystem::path& path) {
  if (auto* const link = linkTo(key)) {
    files_[key].accept(id, path, *link);
    saveFiles(key);
    changed_ = true;
  }
}

void Node::stopFile(const net::Key& key, const std::uint32_t id, const bool sending) {
  files_[key].stop(id, sending, linkTo(key));
  saveFiles(key);
  changed_ = true;
}

// What is needed to go on with them after a restart, whenever that changes.
void Node::saveFiles(const net::Key& key) {
  auto now = files_[key].unfinished();
  if (auto& before = savedFiles_[key]; now != before) {
    before = std::move(now);
    if (parts_.onFiles) {
      parts_.onFiles(key, before);
    }
  }
}

void Node::setStatus(const desktop::Status& status, const bool seesScreen, const bool usesInput) {
  status_ = status;
  seesScreen_ = seesScreen;
  usesInput_ = usesInput;
  for (const auto& [id, peer] : peers_) {
    if (auto* const link = endpoint_.link(id); link != nullptr && peer->session) {
      tellAbout(*peer, *link);
    }
  }
}

void Node::setSlowWifi(const bool on) {
  isOnSlowWifi_ = on;
  setStatus(status_, seesScreen_, usesInput_);
}

void Node::tellAbout(Peer& peer, net::Link& link) const {
  const auto* const known = settings_.find(peer.key);
  if (known == nullptr || status_.system.empty()) { // Nobody said yet how it is.
    return;
  }
  using session::Allows;
  const auto combine = [](const bool person, const bool system) {
    return !person ? Allows::no : system ? Allows::yes : Allows::notTheSystem;
  };
  peer.session->tellAbout(
      {.status = status_,
       .screen = combine(known->may.screen, seesScreen_),
       .input = combine(known->may.allInput() && !keepsInput_.contains(peer.key), usesInput_),
       .clipboard = combine(known->may.clipboard, true),
       .share = combine(known->may.share, true),
       .shell = combine(known->may.shell, true),
       .isClosed = isClosed_,
       .working = known->may.screen ? working_ : std::string{},
       .waits = waits_,
       .isOnSlowWifi = isOnSlowWifi_,
       .meeting = mayMeet(*known) ? meeting_ : session::MeetingPlace{}},
      link);
}

void Node::setScreens(std::vector<video::Screen> screens) {
  screens_ = std::move(screens);
  for (const auto& [id, peer] : peers_) {
    if (auto* const link = endpoint_.link(id); link != nullptr && peer->session) {
      peer->session->setScreens(screens_, *link);
    }
  }
}

void Node::sendCopied(const clipboard::Content& content) {
  for (const auto& [id, peer] : peers_) {
    auto* const link = endpoint_.link(id);
    if (link != nullptr && sharesClipboard(*peer)) {
      session::ClipboardShare::send(content, *link);
    }
  }
}

void Node::run() {
  const auto now = endpoint_.now();
  forgetEnded();
  findDirectWays();
  updateCommands();
  const auto portsAt = updatePorts(now);
  if (now >= lookAgainAt_) {
    look();
  }
  if (const auto network = endpoint_.network(); std::exchange(network_, network) != network) {
    callAgainAt_.clear(); // Others may be in reach now.
  }
  auto until = std::min({lookAgainAt_, callAgain(now), forgetNearby(now), portsAt});
  if (!callAgainAt_.empty()) {
    until = std::min(until, now + kLookEvery); // Whether the network changed.
  }
  std::erase_if(calls_, [&](const auto& call) {
    if (!call->links.empty() || call->lookingUp > 0) {
      return false;
    }
    if (call->pairs) {
      parts_.onNotice({Notice::What::noAnswer, call->key.value_or(net::Key{}), call->name});
    }
    changed_ = true;
    return true;
  });
  until = std::min(until, updateCall(now));
  for (const auto& [id, peer] : peers_) {
    auto* const link = endpoint_.link(id);
    if (link != nullptr && peer->session) {
      std::erase_if(peer->settling, [&](const auto& each) {
        const auto isCalm = peer->session->viewer().settled(each.first);
        if (isCalm) {
          each.second(*isCalm);
        }
        return isCalm.has_value();
      });
      tellWhoMoved(*peer);
      until = std::min(
          {until, peer->session->update(*link, now), files_[peer->key].update(*link, now)});
      saveFiles(peer->key);
    }
  }
  tellWhoWorks(now);
  until = std::min({until, publish(now), noteUse(now)});
  if (std::ranges::any_of(
          peers_, [](const auto& each) { return pathTo(each.second->address) == Path::relay; })) {
    until = std::min(until, now + kLookOutsideEvery);
  }
  if (auto event = endpoint_.run(until)) {
    handle(*event, endpoint_.now());
  }
}

void Node::sayGoodbye() {
  for (const auto& [id, peer] : peers_) {
    endpoint_.close(id);
  }
  static_cast<void>(endpoint_.run(endpoint_.now()));
}

// ---- connections ----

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

net::Link* Node::linkTo(const net::Key& key) {
  const auto* const peer = find(key);
  return peer != nullptr && peer->session ? endpoint_.link(peer->id) : nullptr;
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
  } else if (const auto* const moved = std::get_if<net::Moved>(&event)) {
    if (const auto peer = peers_.find(moved->id); peer != peers_.end()) {
      peer->second->address = moved->address;
      journal::write("moved", {{"id", idOf(peer->second->key)},
                               {"route", app::nameOf(pathTo(moved->address))}});
      peer->second->toldReach.reset(); // Back at the relay, both have to begin again.
      changed_ = true;
    }
  } else if (const auto* const received = std::get_if<net::Received>(&event)) {
    const auto peer = peers_.find(received->id);
    auto* const link = endpoint_.link(received->id);
    if (peer == peers_.end() || link == nullptr) {
      return;
    }
    onReceived(*peer->second, received->event, *link, now);
  }
}

void Node::onReceived(Peer& peer, const net::Event& event, net::Link& link, const Time now) {
  const auto* const message = std::get_if<net::MessageReceived>(&event);
  if (const auto* const datagram = std::get_if<net::DatagramReceived>(&event)) {
    call_.onDatagram(peer.key, datagram->data);
  }
  if (!peer.session && peer.meeting.stage() == Meet::done) {
    startSession(peer); // The other computer uses this one of two.
  }
  if (!peer.session) {
    if (message != nullptr) {
      peer.meeting.on(message->message, link);
      progress(peer);
    }
    return;
  }
  if (message != nullptr && message->stream == net::Stream::control) {
    if (call_.on(peer.key, message->message, now)) {
      return;
    }
    auto& chat = chats_[peer.key];
    const auto last = chat.talk().lastTheirs;
    if (chat.on(message->message, link)) {
      parts_.onTalk(peer.key, chat.talk());
      if (chat.talk().lastTheirs != last) {
        parts_.onNotice({Notice::What::said, peer.key, nameOf(peer)});
      }
      changed_ = true;
      return;
    }
  }
  if (message != nullptr &&
      (message->stream == net::Stream::control || message->stream == net::Stream::bulk)) {
    if (commandsOf(peer.key).on(message->message)) {
      changed_ = true;
      return;
    }
    if (const auto doors = doors_.find(peer.key); doors != doors_.end()) {
      const auto [isOurs, isNews] = doors->second->on(message->message, link);
      changed_ = changed_ || isNews;
      if (isOurs) {
        return;
      }
    }
    if (portsOf(peer.key).on(message->message, now)) {
      allowPorts();
      changed_ = true;
      return;
    }
    if (const auto* const order = orders_[peer.key].on(message->message, now)) {
      if (parts_.onOrder) {
        parts_.onOrder(peer.key, *order);
      }
      return;
    }
    auto& files = files_[peer.key];
    const auto offers = files.files().size();
    if (files.on(message->message, link)) {
      if (files.files().size() != offers) {
        parts_.onNotice({Notice::What::offered, peer.key, nameOf(peer)});
      }
      changed_ = true;
      return;
    }
  }
  onSession(peer, event, link, now);
}

std::string Node::nameOf(const Peer& peer) {
  const auto* const known = settings_.find(peer.key);
  return known == nullptr ? peer.meeting.name() : known->name;
}

// Whoever uses the other computer decides. On the other one the settings do.
bool Node::sharesClipboard(const Peer& peer) const {
  const auto use = uses_.find(peer.key);
  return peer.session && peer.session->sharesClipboard() &&
         (use == uses_.end() ? settings_.clipboard : use->second.clipboard);
}

namespace {

// Then it is asked for the screen and the rest, one at a time, and coming in gives it nothing.
bool mayDoNothing(const Known& known) {
  return !known.may.screen && !known.may.anyInput();
}

} // namespace

void Node::onSession(Peer& peer, const net::Event& event, net::Link& link, const Time now) {
  using session::Access;
  auto& session = *peer.session;
  const auto before = session.ours();
  const auto theirsBefore = session.theirs();
  const bool wasOurTurn = session.isOurTurn();
  session.on(event, link, now);
  changed_ |= session.isOurTurn() != wasOurTurn;
  rememberMeeting(peer);

  for (const auto& answer : session.answers()) {
    if (const auto asked = peer.asked.extract(answer.number)) {
      asked.mapped()(answer.content);
    }
  }
  // A program is there to use this computer, and asks for each thing once. A person asks for each
  // session.
  if (peer.isNewHost && session.isProgram()) {
    peer.isNewHost = false;
    changeSettings([&](Settings& settings) {
      if (auto* const host = settings.find(peer.key)) {
        host->withoutAsking = true;
      }
    });
  }
  if (session.controller().clicksLeftOut() > 0) {
    parts_.onNotice({Notice::What::hung, peer.key, nameOf(peer)});
  }
  if (const auto on = session.wantsTurn()) {
    for (const auto& [id, other] : peers_) {
      if (other->session && other->session->isProgram()) {
        other->session->yield(*on, now);
      }
    }
  }
  followIntroduction(peer);
  if (const auto phone = session.takeBrought(); phone && settings_.find(peer.key) != nullptr) {
    joinPhone(*phone, peer.key, peer.address);
  }
  if (const auto reach = session.reach()) {
    peer.reach = *reach;
    offer(peer);
  }
  auto* const known = settings_.find(peer.key);
  if (const auto kind = kindOf(session);
      known != nullptr && kind && *kind != known->kind &&
      !waysToPhones_.contains(peer.key)) { // Those are part of an app on a phone.
    known->kind = *kind;
    parts_.onSettings(settings_);
    changed_ = true;
  }
  if (const auto wants = session.wantsUsAwake(); wants && known != nullptr) {
    known->wantsUsAwake = *wants;
    parts_.onSettings(settings_);
    session.tellAwake(*wants, link);
  }

  if (session.theirs() == Access::none && theirsBefore != Access::none) {
    allowed_.erase(peer.key); // It stopped, and did not just start.
  } else if (session.theirs() == Access::asked) {
    const auto allowed = allowed_.find(peer.key);
    const bool isAllowed = allowed != allowed_.end() && now < allowed->second.until;
    if (isAllowed && allowed->second.paused) {
      session.pauseForThem(true, link);
    }
    if (isClosed_) {
      session.answer(false, link);
    } else if (isAllowed || (known != nullptr && (known->withoutAsking || mayDoNothing(*known)))) {
      session.answer(true, link);
    }
    changed_ = true;
  }

  const auto use = uses_.find(peer.key);
  if (session.ours() == Access::refused && before != Access::refused) {
    if (use != uses_.end()) {
      parts_.onNotice({before == Access::allowed ? Notice::What::ended : Notice::What::refused,
                       peer.key, nameOf(peer)});
      uses_.erase(use);
    }
    peer.applied = {};
  } else if (use != uses_.end()) {
    // What was asked for just before may only have arrived after it was stopped there.
    // So applyUse still says that it is over.
    if (session.stoppedShowing()) {
      use->second.show = false;
    }
    if (session.tookBack()) {
      use->second.control = false;
    }
    if (session.ours() == Access::allowed) {
      applyUse(peer);
    }
  }
  if (auto content = session.copied(); content && sharesClipboard(peer)) {
    parts_.onCopied(std::move(*content));
  }
  if (const auto* const message = std::get_if<net::MessageReceived>(&event)) {
    changed_ |= message->stream == net::Stream::control;
  }
}

void Node::onConnected(const net::Connected& connected) {
  auto kind = session::Meeting::Call::fromThem;
  std::optional<net::Key> secret;
  std::optional<Introduced> introduced;
  std::vector<std::string> hosts;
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
    kind = (*call)->secret  ? session::Meeting::Call::fromUsInvited
           : (*call)->pairs ? session::Meeting::Call::fromUsToPair
                            : session::Meeting::Call::fromUs;
    secret = (*call)->secret;
    introduced = (*call)->introduced;
    hosts = (*call)->hosts;
    calls_.erase(call);
  }
  if (connected.other == own_) { // Such as someone who typed the address of this computer.
    endpoint_.close(connected.id);
    if (connected.weCalled) {
      parts_.onNotice({Notice::What::itself, own_});
    }
    return;
  }
  auto* const link = endpoint_.link(connected.id);
  if (link == nullptr) {
    return;
  }
  auto peer = std::make_unique<Peer>(connected, kind, settings_.find(connected.other) != nullptr);
  if (secret) {
    peer->wasInvited = true;
    peer->introduced = introduced;
    peer->hosts = std::move(hosts);
    peer->meeting.showInvitation(*secret);
  }
  peer->meeting.start(settings_.name, *link);
  peers_[connected.id] = std::move(peer);
  changed_ = true;
}

void Node::onClosed(const net::LinkId id, const Time now) {
  for (const auto& call : calls_) {
    call->links.erase(id);
  }
  if (const auto peer = peers_.find(id); peer != peers_.end()) {
    const auto closed = std::move(peer->second);
    peers_.erase(peer);
    if (closed->session) {
      journal::write("disconnected",
                     {{"id", idOf(closed->key)}, {"after_ms", now - closed->since}});
    }
    remember(*closed);
    if (closed->session && linkTo(closed->key) == nullptr) {
      call_.onLost(closed->key, now);
    }
    if (auto* const known = settings_.find(closed->key); known != nullptr && closed->session) {
      known->lastSeen = std::chrono::system_clock::now();
      parts_.onSettings(settings_);
    }
    if (settings_.find(closed->key) != nullptr) {
      callAgainAt_[closed->key] = now;
    }
    // One that is paired already can close a connection that it does not need.
    // Strangers can come and go, so only if one of the two people began to pair.
    const bool wasPairing = closed->weCalled || !closed->meeting.code().empty();
    if (wasPairing && settings_.find(closed->key) == nullptr &&
        closed->meeting.stage() != Meet::done && closed->meeting.stage() != Meet::forgotten) {
      parts_.onNotice({Notice::What::notPaired, closed->key, closed->meeting.name()});
    } else if (auto* const other = find(closed->key);
               other != nullptr && !other->session && other->meeting.stage() == Meet::done) {
      startSession(*other);
    }
  }
  changed_ = true;
}

// What goes on when the same computer is back.
void Node::remember(const Peer& peer) {
  if (!peer.session) {
    return;
  }
  files_[peer.key].wait();
  if (peer.session->theirs() == session::Access::allowed) {
    allowed_[peer.key] = {.until = endpoint_.now() + kAllowedFor,
                          .paused = peer.session->pausedForThem().byUs};
  }
}

void Node::onFound(const net::Found& found, const Time now) {
  found_[found.key] = {.name = found.name, .address = found.address, .at = now};
  changed_ = true;
  // It may be at an address that is not known, or that cannot be stored.
  const auto* const peer = find(found.key);
  if (settings_.find(found.key) != nullptr &&
      (peer == nullptr || (shouldMove(*peer) && !isInUse(*peer)))) {
    const auto before =
        std::ranges::find(calls_, found.key, [](const auto& call) { return call->key; });
    before != calls_.end() ? callAddresses(**before, {found.address}) : call(found.key, false);
  } else if (peer != nullptr && peer->session && shouldMove(*peer)) {
    offer(*peer); // Someone uses it, so it moves without a new connection.
  }
}

Time Node::forgetNearby(const Time now) {
  if (std::erase_if(found_, [&](const auto& each) { return now - each.second.at >= kNearbyFor; }) >
      0) {
    changed_ = true;
  }
  auto next = Time::max();
  for (const auto& [key, found] : found_) {
    next = std::min(next, found.at + kNearbyFor);
  }
  return next;
}

bool Node::shouldMove(const Peer& peer) const {
  const auto* const known = settings_.find(peer.key);
  if (known == nullptr || !peer.session) {
    return false;
  }
  const auto path = pathTo(peer.address);
  switch (known->route) {
  case Route::either:
    return path > Path::direct && peer.weCalled; // Otherwise the other computer chose it.
  case Route::local:
    return path > Path::direct;
  case Route::tailnet:
    return path != Path::tailscale;
  }
  return false;
}

bool Node::isInUse(const Peer& peer) const {
  return uses_.contains(peer.key) || (peer.session && peer.session->isSharing());
}

bool Node::mayUse(const Known& known, const net::Address& address) {
  switch (known.route) {
  case Route::either:
    return true;
  case Route::local:
    return pathTo(address) <= Path::direct;
  case Route::tailnet:
    return pathTo(address) == Path::tailscale;
  }
  return true;
}

bool Node::mayCall(const net::Key& key, const net::Address& address) {
  const auto* const known = settings_.find(key);
  if (known == nullptr) {
    return true;
  }
  // While it is connected, only something better is worth it.
  const auto* const peer = find(key);
  return mayUse(*known, address) && (known->route != Route::either || peer == nullptr ||
                                     pathTo(address) < pathTo(peer->address));
}

void Node::call(const net::Key& key, const bool pairs) {
  const auto* const peer = find(key);
  if ((peer != nullptr && !shouldMove(*peer)) ||
      std::ranges::any_of(calls_, [&](const auto& call) { return call->key == key; })) {
    return;
  }
  const auto* const known = settings_.find(key);
  const auto found = found_.find(key);
  const auto name = known != nullptr        ? known->name
                    : found != found_.end() ? found->second.name
                                            : std::string{};
  auto hosts = known == nullptr ? std::vector<std::string>{} : known->addresses;
  if (known != nullptr && !known->meetsAs.empty() &&
      std::ranges::find(hosts, known->meetsAs) == hosts.end()) {
    hosts.insert(hosts.begin(), known->meetsAs); // First, because only so many are called.
  }
  callHosts(name, key, hosts, pairs);
  if (found != found_.end()) {
    callAddresses(*calls_.back(), {found->second.address});
  }
}

void Node::callHosts(const std::string& name, const std::optional<net::Key>& key,
                     const std::vector<std::string>& hosts, const bool pairs) {
  calls_.push_back(std::make_unique<Call>(Call{.name = name, .key = key, .pairs = pairs}));
  auto* const call = calls_.back().get();
  call->lookingUp = static_cast<int>(hosts.size());
  call->hosts = hosts;
  changed_ = true;
  for (const auto& written : hosts) {
    const auto [host, port] = net::split(written);
    parts_.lookUp(host, port.value_or(parts_.portOfOthers), [this, call](const auto& addresses) {
      const auto found = std::ranges::find(calls_, call, &std::unique_ptr<Call>::get);
      if (found != calls_.end()) {
        --call->lookingUp;
        callAddresses(*call, addresses);
      }
    });
  }
}

void Node::callAddresses(Call& call, const std::vector<net::Address>& addresses) {
  for (const auto& address : addresses) {
    if (call.called.size() < kMostAddresses &&
        std::ranges::find(call.called, address) == call.called.end() &&
        (!call.key || mayCall(*call.key, address))) {
      call.called.push_back(address);
      call.links.insert(endpoint_.call(address));
    }
  }
  changed_ = true;
}

void Node::progress(Peer& peer) {
  changed_ = true;
  switch (peer.meeting.stage()) {
  case Meet::failed:
    parts_.onNotice({Notice::What::notPaired, peer.key, peer.meeting.name()});
    return drop(peer.id);
  case Meet::forgotten:
    // The one that does not know the other leaves the end to it, so that it hears it.
    if (const auto* const known = settings_.find(peer.key)) {
      parts_.onNotice({Notice::What::forgotten, peer.key, known->name});
      forget(peer.key);
    }
    return;
  case Meet::done:
    if (!peer.session) {
      startSession(peer);
    }
    return;
  case Meet::invited:
    if (auto* const link = endpoint_.link(peer.id); link != nullptr && isInvited(peer)) {
      peer.wasInvited = true;
      peer.meeting.welcome(*link);
      return progress(peer);
    }
    return drop(peer.id);
  case Meet::waiting:
  case Meet::typeCode:
  case Meet::showCode:
    return;
  }
}

void Node::startSession(Peer& peer) {
  // Both may have called at the same time, or one of them did not notice yet that
  // the connection before is lost. Both use the newest, but which one that is can
  // look different to them. So only one of them, always the same, closes the other
  // connections. The other computer uses whatever is left.
  const bool decides = own_ < peer.key;
  std::vector<net::LinkId> others;
  for (const auto& [id, other] : peers_) {
    if (other.get() != &peer && other->key == peer.key) {
      others.push_back(id);
      remember(*other);
      other->session.reset();
      other->applied = {};
    }
  }
  if (decides) {
    std::ranges::for_each(others, [&](const auto id) { drop(id); });
  }

  // One that is still trying would replace this one, maybe much later.
  std::erase_if(calls_, [&](const auto& call) {
    if (call->key != peer.key) {
      return false;
    }
    std::ranges::for_each(call->links, [&](const auto id) { endpoint_.close(id); });
    return true;
  });

  auto* known = settings_.find(peer.key);
  if (known == nullptr) {
    settings_.known.push_back({.key = peer.key, .name = peer.meeting.name(), .addresses = {}});
    known = &settings_.known.back();
    if (peer.wasInvited) {
      known->may = {.screen = false, .mouse = false, .keys = false, .clipboard = false};
      known->isGuest = !peer.weCalled;
      peer.isNewHost = peer.weCalled;
      known->addresses = peer.hosts; // Another one may be better, or work when this one does not.
    }
    if (peer.introduced) {
      known->may = peer.introduced->may;
      known->sharedBy = peer.introduced->by;
      known->withoutAsking = peer.weCalled; // Someone allowed that already, by allowing to share.
      known->until = peer.introduced->until;
    }
  }
  const auto host = hostOf(peer.address);
  // One that only works on one network interface has to be found again each time.
  // Nobody else can be reached at the address of this computer for itself.
  if (!host.starts_with("fe80:") && (peer.weCalled || !net::isLoopback(peer.address))) {
    // Only one that is not the usual port has to be remembered.
    const auto place =
        peer.address.port == parts_.portOfOthers ? host : net::toString(peer.address);
    std::erase(known->addresses, place);
    known->addresses.insert(known->addresses.begin(), place);
    known->addresses.resize(std::min(known->addresses.size(), kMostAddresses));
  }
  known->lastSeen = std::chrono::system_clock::now();
  parts_.onSettings(settings_);

  peer.since = endpoint_.now();
  journal::write("connected", {{"id", idOf(peer.key)},
                               {"route", app::nameOf(pathTo(peer.address))},
                               {"we_called", peer.weCalled}});

  auto parts = parts_.session();
  parts.devices.speaker = [open = parts.devices.speaker,
                           also = parts_.callDevices.alsoPlayed](const sound::Fill& fill) {
    return open([fill, also](const std::span<float> samples) {
      fill(samples);
      also->give(samples);
    });
  };
  parts.wake = [this] { endpoint_.wake(); };
  parts.onPicture = [this, key = peer.key](video::Picture picture) {
    parts_.onPicture(key, std::move(picture));
  };
  peer.session = std::make_unique<session::Session>(parts);
  if (auto* const link = endpoint_.link(peer.id)) {
    chats_[peer.key].start(*link);
    files_[peer.key].resume(*link);
    orders_[peer.key].reconnect(*link);
    commandsOf(peer.key).reconnect();
    allowCommands();
    if (const auto ports = ports_.find(peer.key); ports != ports_.end()) {
      ports->second->close();
    }
    if (const auto doors = doors_.find(peer.key); doors != doors_.end()) {
      doors->second->reconnect(*link);
    }
    peer.session->setMay(known->may, *link);
    peer.session->keepInput(keepsInput_.contains(peer.key), *link);
    if (parts_.isProgram) {
      peer.session->sayProgram(*link);
    }
    tellAbout(peer, *link);
    peer.session->setScreens(screens_, *link);
    peer.session->tellAwake(known->wantsUsAwake, *link);
    offer(peer);
    applyUse(peer);
    call_.onConnected(peer.key, endpoint_.now());
  }
}

void Node::applyUse(Peer& peer) {
  using session::Access;
  const auto found = uses_.find(peer.key);
  auto* const link = endpoint_.link(peer.id);
  if (found == uses_.end() || link == nullptr) {
    return;
  }
  auto& session = *peer.session;
  if (session.ours() == Access::none || session.ours() == Access::refused) {
    return session.askToUse(*link);
  }
  const auto& screens = session.viewer().screens();
  if (session.ours() != Access::allowed || screens.empty()) {
    return;
  }
  const auto& use = found->second;
  const bool exists =
      use.screen && std::ranges::find(screens, *use.screen, &video::Screen::id) != screens.end();
  const Peer::Applied next{.wish = toWish(exists ? *use.screen : screens.front().id,
                                          settings_.streamOf(peer.key), settings_.prefer,
                                          !parts_.isProgram),
                           .watch = use.show && use.visible,
                           .paused = use.paused,
                           .control = use.show && use.control,
                           .listen = use.show && use.listen,
                           .speak = use.show && use.speak};
  const auto before = std::exchange(peer.applied, next);
  if (next.paused != before.paused) {
    session.pause(next.paused, *link);
  }
  if (next.watch && (!before.watch || next.wish != before.wish)) {
    if (!before.watch) {
      session.pointer().startAgain();
    }
    session.viewer().watch(next.wish, *link);
  } else if (!next.watch && before.watch) {
    session.viewer().stop(*link);
  }
  if (next.control != before.control) {
    if (next.control) {
      session.pointer().forgetShape(); // It comes again.
      session.controller().take(*link);
    } else {
      session.controller().stop(*link);
    }
  }
  if (next.listen != before.listen) {
    session.sound().listen(next.listen, *link);
  }
  if (next.speak != before.speak) {
    session.sound().speak(next.speak);
  }
}

// So that everyone who sees the mouse knows who moves it.
void Node::tellWhoMoved(Peer& peer) {
  const Peer* last = nullptr;
  for (const auto& [id, other] : peers_) {
    if (other->session && other->session->control().place() &&
        (last == nullptr ||
         other->session->control().movedAt() > last->session->control().movedAt())) {
      last = other.get();
    }
  }
  const bool isOther = last != nullptr && last != &peer;
  peer.session->tellOther(isOther ? nameOf(*last) : "",
                          isOther ? last->session->control().place() : std::nullopt);
}

Time Node::callAgain(const Time now) {
  auto next = Time::max();
  bool looks = false;
  for (const auto& known : settings_.known) {
    const auto* const peer = find(known.key);
    if (peer != nullptr && (!shouldMove(*peer) || isInUse(*peer))) {
      callAgainAt_.erase(known.key);
      continue;
    }
    auto& at = callAgainAt_.try_emplace(known.key, now).first->second;
    if (now >= at) {
      at = now + (uses_.contains(known.key) ? Clock::duration{kCallUsedAfter} : kCallAfter);
      looks = true; // It may have another address now.
      // To move to the local network, it has to be found there first. A relay is far away from
      // everyone, so any other way is worth a try.
      if (peer == nullptr || known.route != Route::either || pathTo(peer->address) == Path::relay) {
        call(known.key, false);
      }
    }
    next = std::min(next, at);
  }
  if (looks) {
    endpoint_.look(parts_.portOfOthers);
  }
  return next;
}

std::vector<Computer> Node::describe() {
  const auto now = endpoint_.now();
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
    computer.kind = known.kind;
    computer.lastSeen = known.lastSeen;
    if (const auto use = uses_.find(known.key); use != uses_.end()) {
      computer.use = use->second;
    }
  }
  for (const auto& [key, found] : found_) {
    auto& computer = add(key, found.name);
    computer.nearby = true;
    computer.address = hostOf(found.address);
  }
  for (const auto& call : calls_) {
    if (!call->pairs) {
      continue; // That happens all the time.
    }
    add(call->key.value_or(net::Key{}), call->name).stage = Stage::calling;
  }
  for (const auto& [id, peer] : peers_) {
    if (find(peer->key) != peer.get() || peer->meeting.stage() == Meet::forgotten) {
      continue;
    }
    auto& computer = add(peer->key, peer->meeting.name());
    computer.address = hostOf(peer->address);
    computer.path = pathTo(peer->address);
    if (!peer->session) {
      const auto stage = peer->meeting.stage();
      computer.stage = stage == Meet::typeCode         ? Stage::typeCode
                       : stage == Meet::showCode       ? Stage::showCode
                       : !peer->meeting.code().empty() ? Stage::waiting
                       : computer.known                ? Stage::away // Soon not any more.
                                                       : Stage::calling;
      if (stage == Meet::showCode) {
        computer.code = peer->meeting.code();
      }
      continue;
    }
    auto& session = *peer->session;
    computer.stage = Stage::connected;
    computer.ours = session.ours();
    computer.theirs = session.theirs();
    computer.paused = session.paused();
    computer.pausedForThem = session.pausedForThem();
    computer.watchesUs = session.isWatched();
    computer.controlsUs = session.isControlled();
    computer.keepsInput = session.keepsInput();
    computer.working = session.working(now);
    computer.yields = session.isYielding();
    computer.isOurTurn = session.isOurTurn();
    computer.wantsScreen = session.wantsScreen();
    computer.wantsInput = session.wantsInput();
    computer.wantsShare = session.wantsShare();
    if (const auto commands = commands_.find(peer->key); commands != commands_.end()) {
      computer.wantsShell = commands->second->waiting().value_or("");
      computer.commands = commands->second->running();
    }
    if (const auto ports = ports_.find(peer->key); ports != ports_.end()) {
      computer.wantsPort = ports->second->waiting();
      if (computer.wantsPort && computer.wantsPort->what == session::kWayToPhone) {
        computer.wantsPort.reset(); // Nobody has to answer that. Sharing phones does.
      }
      computer.openPorts = ports->second->open();
      if (const auto way = waysToPhones_.find(computer.key);
          way != waysToPhones_.end() && std::erase(computer.openPorts, way->second) > 0) {
        computer.wayToPhone = way->second;
      }
    }
    if (const auto doors = doors_.find(peer->key); doors != doors_.end()) {
      computer.portsThere = doors->second->ports();
    }
    computer.staysAwake = session.staysAwake();
    computer.about = session.about();
    computer.screens = session.viewer().screens();
    computer.watched = peer->applied.wish.screen;
    computer.dark = session.viewer().dark();
    computer.mayControl = session.controller().allowed();
    computer.mayUseMouse = session.controller().mayUseMouse();
    computer.mayUseKeys = session.controller().mayUseKeys();
    if (const auto& shape = session.pointer().shape();
        shape && (!peer->pointer || *peer->pointer != *shape)) {
      peer->pointer = std::make_shared<const desktop::Pointer>(*shape);
    }
    computer.pointer = peer->pointer;
    computer.pointerAt = session.pointer().seen(session.controller().moves());
    computer.video = session.viewer().statistics(now);
    if (const auto* const link = endpoint_.link(id)) {
      const auto statistics = link->statistics();
      computer.roundTrip = statistics.roundTrip;
      computer.megabits = statistics.bytesPerSecond * 8 / 1e6;
      if (peer->applied.watch && !computer.paused.byThem) {
        computer.trouble = peer->trouble.look(
            {.quiet = computer.mayControl == true
                          ? std::chrono::duration_cast<std::chrono::microseconds>(
                                now - statistics.heardAt)
                          : 0us,
             .kilobits = computer.video.room,
             .late = std::max(statistics.roundTrip, computer.video.delay)},
            now);
        computer.trouble.slowWifiHere = isOnSlowWifi_;
        computer.trouble.slowWifiThere = computer.about && computer.about->isOnSlowWifi;
        if (std::exchange(peer->noted, computer.trouble) != computer.trouble) {
          constexpr std::array<std::string_view, 4> kNames{"none", "silent", "narrow", "late"};
          journal::write("trouble",
                         {{"id", idOf(peer->key)},
                          {"what", kNames.at(static_cast<std::size_t>(computer.trouble.what))},
                          {"amount", computer.trouble.amount},
                          {"slow_wifi_here", computer.trouble.slowWifiHere},
                          {"slow_wifi_there", computer.trouble.slowWifiThere}});
        }
      }
    }
  }
  for (auto& computer : result) {
    if (const auto chat = chats_.find(computer.key); chat != chats_.end()) {
      computer.said = chat->second.talk().said;
    }
    if (const auto files = files_.find(computer.key); files != files_.end()) {
      computer.files = files->second.files();
    }
  }
  return result;
}

Time Node::noteUse(const Time now) {
  constexpr auto kNoteEvery = 1s; // Enough to see later when it was slow.
  if (now < noteAt_) {
    return noteAt_;
  }
  bool isAnyUsed = false;
  for (const auto& [id, peer] : peers_) {
    const auto* const link = endpoint_.link(id);
    if (link == nullptr || !peer->session) {
      continue;
    }
    auto& session = *peer->session;
    auto& note = peer->note;
    const bool uses = peer->applied.watch || peer->applied.control;
    const bool isUsed = uses || session.isWatched() || session.isControlled();
    isAnyUsed |= isUsed;
    if (isUsed != note.wasUsed) {
      note.wasUsed = isUsed;
      if (isUsed) {
        note.since = now;
        journal::write("session_started", {{"id", idOf(peer->key)},
                                           {"we_use_it", uses},
                                           {"route", app::nameOf(pathTo(peer->address))}});
      } else {
        journal::write("session_ended", {{"id", idOf(peer->key)}, {"after_ms", now - note.since}});
      }
    }
    if (!isUsed || !journal::isDetailed()) {
      continue;
    }
    const auto statistics = link->statistics();
    const auto video = session.viewer().statistics(now);
    const auto used = session.usedLately();
    const auto change = statistics.roundTrip - note.roundTrip;
    journal::write("second", {{"id", idOf(peer->key)},
                              {"we_use_it", uses},
                              {"round_trip_ms", statistics.roundTrip},
                              {"changed_ms", change < 0us ? -change : change},
                              {"queue_ms", statistics.waiting},
                              {"heard_ms", now - statistics.heardAt},
                              {"room_kbps", std::llround(statistics.bytesPerSecond * 8 / 1000)},
                              {"sent", statistics.packetsSent - note.sent},
                              {"lost", statistics.packetsLost - note.lost},
                              {"unsent_input", link->unsent(net::Stream::input)},
                              {"unsent_video", link->unsent(net::Stream::video)},
                              {"unsent_other", link->unsent(net::Stream::control) +
                                                   link->unsent(net::Stream::bulk)},
                              {"input_sent", session.controller().sentLately()},
                              {"input_used", used.used},
                              {"input_ms", used.longest},
                              {"clicks_left_out", used.clicksLeftOut},
                              {"pictures", video.pictures},
                              {"picture_kbps", video.bytes * 8 / 1000},
                              {"picture_ms", video.delay}});
    note.roundTrip = statistics.roundTrip;
    note.sent = statistics.packetsSent;
    note.lost = statistics.packetsLost;
  }
  noteAt_ = now + kNoteEvery;
  return isAnyUsed ? noteAt_ : Time::max();
}

Time Node::publish(const Time now) {
  const bool isUsed = std::ranges::any_of(peers_, [](const auto& entry) {
    return entry.second->session && entry.second->session->isSharing();
  });
  if (!changed_ && peers_.empty()) {
    return Time::max();
  }
  const Clock::duration wait = changed_ ? kPublishAtMostEvery
                               : isUsed ? kPublishEvery
                                        : kPublishIdleEvery;
  if (now < published_ + wait) {
    return published_ + wait;
  }
  changed_ = false;
  published_ = now;
  parts_.onView(
      {.computers = describe(), .settings = settings_, .isClosed = isClosed_, .call = callView_});
  return now + kPublishAtMostEvery;
}

} // namespace app
