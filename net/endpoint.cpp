#include <net/endpoint.hpp>

#include <call.hpp>

#include <algorithm>
#include <cstring>
#include <string_view>

namespace net {
namespace {

using namespace std::chrono_literals;

// A changed protocol gets another number, so that old and new versions refuse
// each other instead of misunderstanding.
constexpr std::string_view kPrologue = "kapc 1";

// What a packet is, in its first byte.
constexpr std::byte kHandshakePacket{1};
constexpr std::byte kDataPacket{2};

// Unanswered handshake messages are repeated, each time after twice as long.
constexpr auto kFirstRepeat = 250ms;
constexpr auto kGiveUp = 10s;

// Anyone can call. More at once than this is not a real user.
constexpr std::size_t kMostAnswering = 32;

LinkId randomId() {
  LinkId id;
  fillRandom(std::as_writable_bytes(std::span{&id, 1}));
  return id;
}

template <typename Message> Bytes handshakePacket(const Message& message) {
  Bytes text;
  Bytes packet{kHandshakePacket};
  if (kapb::encode(message, text)) {
    packet.insert(packet.end(), text.begin(), text.end());
  }
  return packet;
}

struct Repeated {
  Bytes packet;
  Address address;
  Time since;
  Time next;
  std::chrono::milliseconds wait{kFirstRepeat};
};

} // namespace

struct Endpoint::Calling {
  Handshake handshake;
  Repeated call;
};

struct Endpoint::Answering {
  LinkId theirs{};
  Bytes theirCall;
  Handshake handshake;
  Repeated answer;
};

struct Endpoint::Open {
  LinkId theirs{};
  bool weCalled{};
  Address address;
  Link link;
  Bytes confirm; // Repeated if the answerer did not get it.
};

Endpoint::Endpoint(Socket socket, const KeyPair& own) : socket_{std::move(socket)}, own_{own} {}
Endpoint::~Endpoint() = default;

LinkId Endpoint::call(const Address& to) {
  const auto id = randomId();
  const auto now = Clock::now();
  Handshake handshake{Handshake::Role::caller, own_, std::as_bytes(std::span{kPrologue})};
  const auto first = handshake.write();
  calling_.emplace(id,
                   Calling{std::move(handshake),
                           {.packet = handshakePacket(call::Call{.caller = id, .handshake = first}),
                            .address = to,
                            .since = now,
                            .next = now}});
  return id;
}

Link* Endpoint::link(const LinkId id) {
  const auto found = open_.find(id);
  return found == open_.end() ? nullptr : &found->second.link;
}

void Endpoint::close(const LinkId id) {
  calling_.erase(id);
  if (auto* open = link(id)) {
    open->close();
  }
}

void Endpoint::moveTo(const LinkId id, const Address& address) {
  if (const auto found = open_.find(id); found != open_.end() && found->second.weCalled) {
    found->second.address = address;
  }
}

bool Endpoint::look(const std::uint16_t port) {
  return socket_.sendToAll(port, handshakePacket(call::Look{}));
}

std::optional<EndpointEvent> Endpoint::run(const Time until) {
  for (;;) {
    if (auto event = takeEvent()) {
      return event;
    }
    // Each packet gets its own time. With one time for all, those that came in
    // meanwhile would seem to arrive before they were sent.
    while (const auto received = socket_.receive()) {
      receive(*received, Clock::now());
    }
    const auto now = Clock::now();
    const auto next = send(now);
    if (auto event = takeEvent()) {
      return event;
    }
    if (now >= until) {
      return std::nullopt;
    }
    if (socket_.wait(std::min(next, until))) {
      return std::nullopt;
    }
  }
}

Time Endpoint::send(const Time now) {
  auto next = Time::max();
  const auto repeat = [&](Repeated& message) {
    if (now >= message.next) {
      socket_.send(message.address, message.packet);
      message.next = now + message.wait;
      message.wait *= 2;
    }
    next = std::min(next, message.next);
  };
  std::erase_if(calling_, [&](auto& entry) {
    if (now - entry.second.call.since >= kGiveUp) {
      events_.emplace_back(Closed{entry.first});
      return true;
    }
    repeat(entry.second.call);
    return false;
  });
  std::erase_if(answering_, [&](auto& entry) {
    if (now - entry.second.answer.since >= kGiveUp) {
      return true;
    }
    repeat(entry.second.answer);
    return false;
  });
  for (auto& [id, open] : open_) {
    while (const auto packet = open.link.takePacket(now)) {
      Bytes addressed(1 + sizeof(LinkId));
      addressed.reserve(addressed.size() + packet->size());
      addressed[0] = kDataPacket;
      kapb::store(addressed.data() + 1, open.theirs);
      addressed.insert(addressed.end(), packet->begin(), packet->end());
      socket_.send(open.address, addressed);
    }
    next = std::min(next, open.link.wakeAt());
  }
  return next;
}

std::optional<EndpointEvent> Endpoint::takeEvent() {
  if (events_.empty()) {
    for (auto at = open_.begin(); at != open_.end();) {
      if (auto event = at->second.link.takeEvent()) {
        return Received{at->first, std::move(*event)};
      }
      if (at->second.link.isClosed()) {
        events_.emplace_back(Closed{at->first});
        at = open_.erase(at);
      } else {
        ++at;
      }
    }
  }
  if (events_.empty()) {
    return std::nullopt;
  }
  auto event = std::move(events_.front());
  events_.pop_front();
  return event;
}

void Endpoint::receive(const Socket::Received& received, const Time now) {
  if (received.packet.empty()) {
    return;
  }
  const auto content = ByteView{received.packet}.subspan(1);
  if (received.packet[0] == kDataPacket) {
    onData(content, received.from, now);
  } else if (received.packet[0] == kHandshakePacket) {
    onCall(content, received.from, now);
    onAnswer(content, received.from, now);
    onConfirm(content, received.from, now);
    onLook(content, received.from);
    onHere(content, received.from);
  }
}

void Endpoint::onCall(const ByteView packet, const Address& from, const Time now) {
  const auto message = kapb::decode<call::Call>(packet);
  if (!message) {
    return;
  }
  for (auto& [id, answering] : answering_) {
    if (std::ranges::equal(answering.theirCall, packet)) {
      answering.answer.next = now; // They did not get the answer.
      return;
    }
  }
  if (answering_.size() >= kMostAnswering) {
    return;
  }
  Handshake handshake{Handshake::Role::answerer, own_, std::as_bytes(std::span{kPrologue})};
  if (!handshake.read(message->handshake)) {
    return;
  }
  const auto id = randomId();
  const auto reply = handshake.write();
  auto answer =
      handshakePacket(call::Answer{.caller = message->caller, .answerer = id, .handshake = reply});
  answering_.emplace(
      id, Answering{
              .theirs = message->caller,
              .theirCall = {packet.begin(), packet.end()},
              .handshake = std::move(handshake),
              .answer = {.packet = std::move(answer), .address = from, .since = now, .next = now}});
}

void Endpoint::onAnswer(const ByteView packet, const Address& from, const Time now) {
  const auto message = kapb::decode<call::Answer>(packet);
  if (!message) {
    return;
  }
  if (const auto found = open_.find(message->caller);
      found != open_.end() && found->second.theirs == message->answerer) {
    socket_.send(from, found->second.confirm); // They did not get it.
    return;
  }
  const auto found = calling_.find(message->caller);
  if (found == calling_.end()) {
    return;
  }
  // A copy, so that a wrong answer does not spoil the real one.
  auto handshake = found->second.handshake;
  if (!handshake.read(message->handshake)) {
    return;
  }
  const auto last = handshake.write();
  auto confirm = handshakePacket(call::Confirm{.answerer = message->answerer, .handshake = last});
  socket_.send(from, confirm);
  calling_.erase(found);
  open(message->caller, message->answerer, handshake, from, true, std::move(confirm), now);
}

void Endpoint::onConfirm(const ByteView packet, const Address& from, const Time now) {
  const auto message = kapb::decode<call::Confirm>(packet);
  const auto found = message ? answering_.find(message->answerer) : answering_.end();
  if (found == answering_.end()) {
    return;
  }
  auto handshake = found->second.handshake;
  if (!handshake.read(message->handshake)) {
    return;
  }
  const auto theirs = found->second.theirs;
  answering_.erase(found);
  open(message->answerer, theirs, handshake, from, false, {}, now);
}

void Endpoint::onLook(const ByteView packet, const Address& from) {
  if (name_.empty() || !kapb::decode<call::Look>(packet)) {
    return;
  }
  call::Here here{.name = name_};
  std::memcpy(here.key.data(), own_.open.data(), here.key.size());
  socket_.send(from, handshakePacket(here));
}

void Endpoint::onHere(const ByteView packet, const Address& from) {
  const auto here = kapb::decode<call::Here>(packet);
  if (!here) {
    return;
  }
  Found found{.name = std::string{here->name}, .address = from};
  std::memcpy(found.key.data(), here->key.data(), found.key.size());
  if (found.key != own_.open) {
    events_.emplace_back(std::move(found));
  }
}

void Endpoint::open(const LinkId ours, const LinkId theirs, const Handshake& handshake,
                    const Address& address, const bool weCalled, Bytes confirm, const Time now) {
  open_.emplace(ours, Open{.theirs = theirs,
                           .weCalled = weCalled,
                           .address = address,
                           .link = Link{handshake.ciphers(), now},
                           .confirm = std::move(confirm)});
  events_.emplace_back(Connected{.id = ours,
                                 .weCalled = weCalled,
                                 .other = handshake.other(),
                                 .transcript = handshake.transcript(),
                                 .address = address});
}

void Endpoint::onData(const ByteView packet, const Address& from, const Time now) {
  if (packet.size() < sizeof(LinkId)) {
    return;
  }
  const auto found = open_.find(kapb::load<LinkId>(packet.data()));
  if (found == open_.end()) {
    return;
  }
  auto& open = found->second;
  if (open.link.receive(packet.subspan(sizeof(LinkId)), now) && !open.weCalled) {
    open.address = from; // The caller may have moved to another network.
  }
}

} // namespace net
