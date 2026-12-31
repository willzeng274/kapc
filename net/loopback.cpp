#include "platform.hpp"

#include <net/loopback.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace net {
namespace {

// As much as TLS puts into one piece.
constexpr std::size_t kPart = 16'384;
constexpr int kBacklog = 16; // A page in a browser opens six connections at once.

#ifdef _WIN32
bool isBusy(const int error) {
  return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS;
}
#else
bool isBusy(const int error) {
  return error == EAGAIN || error == EWOULDBLOCK || error == EINPROGRESS || error == EINTR;
}
#endif

void set(const Descriptor descriptor, const int level, const int option) {
  constexpr int kOn = 1;
  setsockopt(descriptor, level, option, reinterpret_cast<const char*>(&kOn), sizeof(kOn));
}

// The address of this computer for itself, in one of its two forms.
struct Own {
  sockaddr_storage raw{};
  socklen_t size{};
};
Own own(const int family, const std::uint16_t port) {
  Own result;
  if (family == AF_INET) {
    auto& raw = reinterpret_cast<sockaddr_in&>(result.raw);
    raw.sin_family = AF_INET;
    raw.sin_port = htons(port);
    raw.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    result.size = sizeof(raw);
  } else {
    auto& raw = reinterpret_cast<sockaddr_in6&>(result.raw);
    raw.sin6_family = AF_INET6;
    raw.sin6_port = htons(port);
    raw.sin6_addr = in6addr_loopback;
    result.size = sizeof(raw);
  }
  return result;
}

Descriptor open(const int family) {
  const auto descriptor = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
  if (descriptor != kNoDescriptor) {
    setNonBlocking(descriptor);
#ifdef __APPLE__
    set(descriptor, SOL_SOCKET, SO_NOSIGPIPE);
#endif
  }
  return descriptor;
}

#ifdef MSG_NOSIGNAL
constexpr int kNoSignal = MSG_NOSIGNAL;
#else
constexpr int kNoSignal = 0;
#endif

} // namespace

struct Loopback::State {
  struct Listener {
    Descriptor descriptor;
    std::uint16_t port;
  };
  struct Connection {
    Descriptor descriptor{kNoDescriptor};
    std::uint16_t port{};
    int family{AF_INET};
    bool isConnecting{};
    std::size_t mayRead{};
    Bytes toWrite{};
    bool isEnding{}; // After the rest is written.
    bool isLeaving{};
    bool hasSentEnd{};
    bool hasEnded{}; // The program did.
    bool isDropped{};
  };

  explicit State(std::function<void()> wakeUp) : wake{std::move(wakeUp)} {
    startNetworking();
    // Sends to itself to end a wait. Unlike a pipe, this works on Windows too.
    bell = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    auto [raw, size] = own(AF_INET, 0);
    static_cast<void>(::bind(bell, reinterpret_cast<const sockaddr*>(&raw), size));
    ::getsockname(bell, reinterpret_cast<sockaddr*>(&raw), &size);
    static_cast<void>(::connect(bell, reinterpret_cast<const sockaddr*>(&raw), size));
    setNonBlocking(bell);
    thread = std::thread{[this] {
      while (!isOver) {
        turn();
      }
    }};
  }
  ~State() {
    isOver = true;
    ring();
    thread.join();
    for (const auto& listener : listeners) {
      closeDescriptor(listener.descriptor);
    }
    for (const auto& [id, connection] : connections) {
      if (connection.descriptor != kNoDescriptor) {
        closeDescriptor(connection.descriptor);
      }
    }
    closeDescriptor(bell);
  }

  void ring() const {
    constexpr char kAnything = 0;
    static_cast<void>(::send(bell, &kAnything, sizeof(kAnything), 0));
  }

  void turn() {
    std::vector<pollfd> waiting{{bell, POLLIN, 0}};
    std::vector<Id> ids;
    std::size_t listening = 0;
    bool isConnecting = false;
    {
      const std::scoped_lock lock{mutex};
      for (const auto& listener : listeners) {
        waiting.push_back({listener.descriptor, POLLIN, 0});
      }
      listening = listeners.size();
      for (const auto& [id, connection] : connections) {
        short wanted = 0;
        isConnecting = isConnecting || connection.isConnecting;
        if (connection.isConnecting || !connection.toWrite.empty()) {
          wanted |= POLLOUT;
        }
        if (!connection.isConnecting && !connection.hasEnded && connection.mayRead > 0) {
          wanted |= POLLIN;
        }
        // One that was closed there would end every wait at once.
        if (wanted != 0) {
          waiting.push_back({connection.descriptor, wanted, 0});
          ids.push_back(id);
        }
      }
    }
    // Before Windows 10 2004, nothing there tells that nobody listens to a port.
    constexpr int kForever = -1;
    constexpr int kLookEvery = 100; // Milliseconds
    waitFor(waiting.data(), static_cast<unsigned>(waiting.size()),
            isConnecting ? kLookEvery : kForever);
    if (waiting[0].revents != 0) {
      std::array<char, 64> rings;
      while (::recv(bell, rings.data(), rings.size(), 0) > 0) {
      }
    }
    bool isNew = false;
    {
      const std::scoped_lock lock{mutex};
      for (std::size_t at = 0; at < listening && at < listeners.size(); ++at) {
        if (waiting[1 + at].revents != 0 && listeners[at].descriptor == waiting[1 + at].fd) {
          accept(listeners[at]);
        }
      }
      std::map<Id, short> came;
      for (std::size_t at = 0; at < ids.size(); ++at) {
        came[ids[at]] = waiting[1 + listening + at].revents;
      }
      for (auto& [id, connection] : connections) {
        serve(id, connection, came[id]);
      }
      std::erase_if(connections, [](const auto& each) {
        if (each.second.isDropped && each.second.descriptor != kNoDescriptor) {
          closeDescriptor(each.second.descriptor);
        }
        return each.second.isDropped;
      });
      isNew = !events.empty();
    }
    if (isNew) {
      wake();
    }
  }

  void accept(const Listener& listener) {
    const auto descriptor = ::accept(listener.descriptor, nullptr, nullptr);
    if (descriptor == kNoDescriptor) {
      return;
    }
    setNonBlocking(descriptor);
#ifdef __APPLE__
    set(descriptor, SOL_SOCKET, SO_NOSIGPIPE);
#endif
    set(descriptor, IPPROTO_TCP, TCP_NODELAY);
    const auto id = ++lastId;
    connections[id] = {.descriptor = descriptor, .port = listener.port};
    events.push_back({.what = Event::What::came, .id = id, .port = listener.port});
  }

  // Some programs only listen to one of the two addresses. False if nobody does.
  static bool begin(Connection& connection) {
    connection.isConnecting = true;
    for (; connection.family != AF_UNSPEC;
         connection.family = connection.family == AF_INET ? AF_INET6 : AF_UNSPEC) {
      connection.descriptor = open(connection.family);
      const auto [raw, size] = own(connection.family, connection.port);
      if (connection.descriptor != kNoDescriptor &&
          (::connect(connection.descriptor, reinterpret_cast<const sockaddr*>(&raw), size) == 0 ||
           isBusy(lastError()))) {
        return true;
      }
      if (connection.descriptor != kNoDescriptor) {
        closeDescriptor(std::exchange(connection.descriptor, kNoDescriptor));
      }
    }
    return false;
  }

  void fail(const Id id, Connection& connection) {
    if (!connection.isDropped) {
      connection.isDropped = true;
      events.push_back({.what = Event::What::gone, .id = id});
    }
  }

  void serve(const Id id, Connection& connection, const short came) {
    if (connection.isDropped) {
      return;
    }
    if (connection.isConnecting) {
      int error = 0;
      socklen_t size = sizeof(error);
      getsockopt(connection.descriptor, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error),
                 &size);
      if (error != 0) {
        closeDescriptor(std::exchange(connection.descriptor, kNoDescriptor));
        connection.family = connection.family == AF_INET ? AF_INET6 : AF_UNSPEC;
        if (!begin(connection)) {
          fail(id, connection);
        }
        return;
      }
      if ((came & POLLOUT) == 0) {
        return;
      }
      connection.isConnecting = false;
      set(connection.descriptor, IPPROTO_TCP, TCP_NODELAY);
    }
    if (!write(id, connection) || !read(id, connection, came)) {
      return fail(id, connection);
    }
    if (connection.isEnding && connection.toWrite.empty() && !connection.hasSentEnd) {
      connection.hasSentEnd = true;
#ifdef _WIN32
      ::shutdown(connection.descriptor, SD_SEND);
#else
      ::shutdown(connection.descriptor, SHUT_WR);
#endif
    }
    if (connection.hasSentEnd && (connection.hasEnded || connection.isLeaving)) {
      fail(id, connection);
    }
  }

  bool write(const Id id, Connection& connection) {
    std::size_t done = 0;
    while (done < connection.toWrite.size()) {
      const auto size = ::send(
          connection.descriptor, reinterpret_cast<const char*>(connection.toWrite.data()) + done,
          static_cast<BufferSize>(connection.toWrite.size() - done), kNoSignal);
      if (size < 0 && !isBusy(lastError())) {
        return false;
      }
      if (size <= 0) {
        break;
      }
      done += static_cast<std::size_t>(size);
    }
    if (done > 0) {
      connection.toWrite.erase(connection.toWrite.begin(),
                               connection.toWrite.begin() + static_cast<std::ptrdiff_t>(done));
      events.push_back({.what = Event::What::written, .id = id, .size = done});
    }
    return true;
  }

  bool read(const Id id, Connection& connection, const short came) {
    if ((came & (POLLIN | POLLHUP | POLLERR)) == 0 || connection.hasEnded ||
        connection.mayRead == 0) {
      return true;
    }
    Bytes data(std::min(connection.mayRead, kPart));
    const auto size = ::recv(connection.descriptor, reinterpret_cast<char*>(data.data()),
                             static_cast<BufferSize>(data.size()), 0);
    if (size < 0) {
      return isBusy(lastError());
    }
    if (size == 0) {
      connection.hasEnded = true;
      events.push_back({.what = Event::What::ended, .id = id});
      return true;
    }
    data.resize(static_cast<std::size_t>(size));
    connection.mayRead -= data.size();
    events.push_back({.what = Event::What::arrived, .id = id, .data = std::move(data)});
    return true;
  }

  // Calls it with the connection, if there is one.
  void change(const Id id, const auto& what) {
    {
      const std::scoped_lock lock{mutex};
      const auto found = connections.find(id);
      if (found == connections.end() || found->second.isDropped) {
        return;
      }
      what(found->second);
    }
    ring();
  }

  const std::function<void()> wake;
  Descriptor bell{kNoDescriptor};
  std::mutex mutex; // For the next four.
  std::vector<Listener> listeners;
  std::map<Id, Connection> connections;
  std::vector<Event> events;
  Id lastId{};
  std::atomic<bool> isOver{};
  std::thread thread; // Last, because it uses the others.
};

Loopback::Loopback(std::function<void()> wake) : state_{std::make_unique<State>(std::move(wake))} {}
Loopback::~Loopback() = default;

bool Loopback::listen(const std::uint16_t port) {
  // Programs take either for localhost, so both have to be free.
  std::vector<State::Listener> made;
  for (const int family : {AF_INET, AF_INET6}) {
    const auto descriptor = open(family);
    if (descriptor == kNoDescriptor) {
      continue; // This computer has no such addresses.
    }
#ifndef _WIN32 // There it would let two programs have the same port.
    set(descriptor, SOL_SOCKET, SO_REUSEADDR);
#endif
    if (family == AF_INET6) {
      set(descriptor, IPPROTO_IPV6, IPV6_V6ONLY);
    }
    const auto [raw, size] = own(family, port);
    if (::bind(descriptor, reinterpret_cast<const sockaddr*>(&raw), size) != 0 ||
        ::listen(descriptor, kBacklog) != 0) {
      const bool isTaken = lastError() == kAlreadyUsed;
      closeDescriptor(descriptor);
      if (isTaken || family == AF_INET) {
        std::ranges::for_each(made, [](const auto& each) { closeDescriptor(each.descriptor); });
        return false;
      }
      continue;
    }
    made.push_back({descriptor, port});
  }
  {
    const std::scoped_lock lock{state_->mutex};
    state_->listeners.insert(state_->listeners.end(), made.begin(), made.end());
  }
  state_->ring();
  return !made.empty();
}

void Loopback::stopListening(const std::uint16_t port) {
  {
    const std::scoped_lock lock{state_->mutex};
    std::erase_if(state_->listeners, [&](const auto& each) {
      if (each.port == port) {
        closeDescriptor(each.descriptor);
      }
      return each.port == port;
    });
  }
  state_->ring();
}

void Loopback::connect(const Id id, const std::uint16_t port) {
  {
    const std::scoped_lock lock{state_->mutex};
    auto& connection = state_->connections[id];
    connection.port = port;
    if (!State::begin(connection)) {
      state_->fail(id, connection);
    }
  }
  state_->ring();
}

void Loopback::mayRead(const Id id, const std::size_t more) {
  state_->change(id, [&](auto& connection) { connection.mayRead += more; });
}
void Loopback::write(const Id id, Bytes data) {
  state_->change(id, [&](auto& connection) {
    connection.toWrite.insert(connection.toWrite.end(), data.begin(), data.end());
  });
}
void Loopback::end(const Id id) {
  state_->change(id, [](auto& connection) { connection.isEnding = true; });
}
void Loopback::leave(const Id id) {
  state_->change(id, [](auto& connection) { connection.isEnding = connection.isLeaving = true; });
}
void Loopback::drop(const Id id) {
  state_->change(id, [](auto& connection) { connection.isDropped = true; });
}

std::vector<Loopback::Event> Loopback::takeEvents() {
  const std::scoped_lock lock{state_->mutex};
  return std::exchange(state_->events, {});
}

} // namespace net
