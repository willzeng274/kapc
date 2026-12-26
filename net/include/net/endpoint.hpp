#pragma once

#include <net/link.hpp>
#include <net/socket.hpp>

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <variant>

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
using EndpointEvent = std::variant<Connected, Received, Closed>;

// Every connection of this computer, on one socket. For one thread, except wake.
class Endpoint {
public:
  Endpoint(Socket socket, const KeyPair& own);
  ~Endpoint();

  [[nodiscard]] LinkId call(const Address& to);
  // Nothing if the link is closed.
  [[nodiscard]] Link* link(LinkId id);
  void close(LinkId id);

  // Uses another address from now on, for example another network of the same
  // computer. Only for a link that we called. The other side follows by itself.
  void moveTo(LinkId id, const Address& address);

  // Sends and receives until something happens, but no longer than this.
  [[nodiscard]] std::optional<EndpointEvent> run(Time until);
  void wake() { socket_.wake(); }
  [[nodiscard]] std::uint16_t port() const { return socket_.port(); }

private:
  struct Calling;
  struct Answering;
  struct Open;

  void receive(const Socket::Received& received, Time now);
  void onCall(ByteView packet, const Address& from, Time now);
  void onAnswer(ByteView packet, const Address& from, Time now);
  void onConfirm(ByteView packet, const Address& from, Time now);
  void onData(ByteView packet, const Address& from, Time now);
  void open(LinkId ours, LinkId theirs, const Handshake& handshake, const Address& address,
            bool weCalled, Bytes confirm, Time now);
  [[nodiscard]] std::optional<EndpointEvent> takeEvent();
  // Returns when to come back.
  [[nodiscard]] Time send(Time now);

  Socket socket_;
  KeyPair own_;
  std::map<LinkId, Calling> calling_;
  std::map<LinkId, Answering> answering_;
  std::map<LinkId, Open> open_;
  std::deque<EndpointEvent> events_;
};

} // namespace net
