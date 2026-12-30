#pragma once

#include <net/link.hpp>
#include <net/socket.hpp>
#include <net/wire.hpp>

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace net {

// Picked at random, so that nobody else can guess it.
using LinkId = std::uint32_t;

struct Connected {
  LinkId id{};
  bool weCalled{};
  Key other{}; // Who it is. Check that you know them.
  Hash transcript{};
  Address address;
};
struct Received {
  LinkId id{};
  Event event;
};
// Nobody answered, or the link is over.
struct Closed {
  LinkId id{};
};
// A computer answered look. Anyone can claim any key here.
struct Found {
  Key key{};
  std::string name;
  Address address;
};
// The link takes another way now, without a break.
struct Moved {
  LinkId id{};
  Address address;
};
using EndpointEvent = std::variant<Connected, Received, Closed, Found, Moved>;

// Every connection of this computer, on one wire. For one thread, except wake.
class Endpoint {
public:
  Endpoint(std::unique_ptr<Wire> wire, const KeyPair& own);
  Endpoint(Socket socket, const KeyPair& own)
      : Endpoint{std::make_unique<Socket>(std::move(socket)), own} {}
  ~Endpoint();

  [[nodiscard]] LinkId call(const Address& to);
  // Nothing if the link is closed.
  [[nodiscard]] Link* link(LinkId id);
  void close(LinkId id);

  // Uses another address from now on, for example another network of the same
  // computer. Only for a link that we called. The other side follows by itself.
  void moveTo(LinkId id, const Address& address);

  // Where the other computer may be reached too. It has to do the same with ours, at about
  // the same time. The link takes the best way that works, and another one when that ends.
  void offer(LinkId id, const std::vector<Address>& addresses);
  void setOutside(Wire::Outside outside) { wire_->setOutside(outside); }
  [[nodiscard]] std::vector<Address> outside() { return wire_->outside(); }

  // Answers other computers on the local network that look for some. Not with an
  // empty name.
  void beFoundAs(std::string name) { name_ = std::move(name); }
  // False if no network can do this.
  bool look(std::uint16_t port);

  // Sends and receives until something happens, but no longer than this, and only
  // until another thread calls wake.
  [[nodiscard]] std::optional<EndpointEvent> run(Time until);
  void wake() { wire_->wake(); }
  [[nodiscard]] std::uint16_t port() const { return wire_->port(); }
  [[nodiscard]] std::uint64_t network() { return wire_->network(); }
  [[nodiscard]] Time now() const { return wire_->now(); }

private:
  struct Calling;
  struct Answering;
  struct Open;

  void receive(const Wire::Received& received, Time now);
  void onCall(ByteView packet, const Address& from, Time now);
  void onAnswer(ByteView packet, const Address& from, Time now);
  void onConfirm(ByteView packet, const Address& from, Time now);
  void onLook(ByteView packet, const Address& from);
  void onHere(ByteView packet, const Address& from);
  void onData(ByteView packet, const Address& from, Time now);
  void open(LinkId ours, LinkId theirs, const Handshake& handshake, const Address& address,
            bool weCalled, Bytes confirm, Time now);
  [[nodiscard]] std::optional<EndpointEvent> takeEvent();
  void send(const Open& open, const Address& to, ByteView packet);
  // Returns when to come back.
  [[nodiscard]] Time send(Time now);

  std::unique_ptr<Wire> wire_;
  KeyPair own_;
  std::string name_;
  std::map<LinkId, Calling> calling_;
  std::map<LinkId, Answering> answering_;
  std::map<LinkId, Open> open_;
  std::deque<EndpointEvent> events_;
};

} // namespace net
