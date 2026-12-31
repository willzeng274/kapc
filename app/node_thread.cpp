#include "node_thread.hpp"

#include "here.hpp"

#include <journal/guard.hpp>
#include <net/outside_wire.hpp>
#include <net/tailnet_wire.hpp>

#include <algorithm>
#include <mutex>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace app {
namespace {

// After an update the old one can still have it for a moment.
constexpr auto kWaitForPort = std::chrono::seconds{3};
// An error of the network that stays would keep a core busy.
constexpr auto kAfterError = std::chrono::milliseconds{100};
// Nobody notices that it starts so much later.
constexpr auto kTryPortEvery = std::chrono::milliseconds{100};

std::unique_ptr<net::Wire> open(const std::uint16_t port) {
  // The program before this one may just be closing.
  auto socket = net::Socket::open(port);
  for (const auto end = net::Clock::now() + kWaitForPort; !socket && net::Clock::now() < end;) {
    std::this_thread::sleep_for(kTryPortEvery);
    socket = net::Socket::open(port);
  }
  if (!socket) {
    throw std::runtime_error{"port " + std::to_string(port) +
                             " is used by another program, maybe kapc or kaplet"};
  }
  // Nearest to the socket, because what others see belongs to it.
  auto outside = std::make_unique<net::OutsideWire>(
      std::make_unique<net::Socket>(std::move(*socket)), stunServers(), true);
  return std::make_unique<net::TailnetWire>(std::move(outside));
}

// Stays the same, so that others find this computer there again.
net::Key relaySecret(const net::Key& secret) {
  constexpr std::string_view kWhat = "kapc relay";
  const auto hash = net::hash(secret, std::as_bytes(std::span{kWhat}));
  net::Key result;
  std::copy_n(hash.begin(), result.size(), result.begin());
  return result;
}

} // namespace

// Lives on while a name is still being looked up.
struct NodeThread::Inbox {
  using Task = std::function<void(Node&)>;

  std::mutex mutex;
  std::vector<Task> tasks;
  Node* node{}; // Nothing once it is gone.

  void add(Task task) {
    const std::scoped_lock lock{mutex};
    if (node != nullptr) {
      tasks.push_back(std::move(task));
      node->wake();
    }
  }
  std::vector<Task> take() {
    const std::scoped_lock lock{mutex};
    return std::exchange(tasks, {});
  }
};

NodeThread::NodeThread(const std::uint16_t port, Settings settings, Node::Talks talks,
                       Node::Parts parts, const bool isCalled)
    : inbox_{std::make_shared<Inbox>()}, isCalled_{isCalled} {
  parts.lookUp = [inbox = inbox_](const std::string& host, const std::uint16_t to,
                                  Node::Parts::Done done) {
    std::thread{[inbox, host, to, done = std::move(done)] {
      inbox->add([done, addresses = net::lookUp(host, to)](Node&) { done(addresses); });
    }}.detach();
  };
  auto wire = std::make_unique<net::RelayWire>(
      open(port),
      net::RelayWire::Relay{.url = relay(settings.relay), .secret = relaySecret(settings.secret)});
  relay_ = wire.get();
  node_ = std::make_unique<Node>(std::move(wire), std::move(settings), std::move(talks),
                                 std::move(parts));
  inbox_->node = node_.get();
  thread_ = std::thread{[this] {
    while (!stopping_) {
      for (const auto& task : inbox_->take()) {
        journal::guard("task", [&] { task(*node_); });
      }
      const bool isFine = journal::guard("node", [&] {
        relay_->meetAt(relay(node_->settings().relay));
        inviteWaiting();
        relay_->beCalled(isCalled_ || !waiting_.empty() || node_->isExpecting());
        // It stays the same, so nobody has to forget it while the relay is away.
        if (auto address = relayAddress()) {
          node_->setMeetingPlace(
              {.address = std::move(*address), .relay = relayForOthers(node_->settings().relay)});
        }
        node_->run();
      });
      if (!isFine) {
        std::this_thread::sleep_for(kAfterError); // Or it could do nothing else.
      }
    }
    journal::guard("goodbye", [&] { node_->sayGoodbye(); });
  }};
}

NodeThread::~NodeThread() {
  stopping_ = true;
  {
    const std::scoped_lock lock{inbox_->mutex};
    inbox_->node = nullptr;
    node_->wake();
  }
  thread_.join();
}

std::optional<std::string> NodeThread::relayAddress() const {
  const auto address = relay_->address();
  return address ? std::optional{net::toString(*address)} : std::nullopt;
}

void NodeThread::inviteAnyone(const std::chrono::seconds time, Node::Invited done) {
  tell([this, time, done = std::move(done)](Node&) {
    waiting_.push_back({.time = time, .done = done});
  });
}

void NodeThread::inviteWaiting() {
  const auto address = waiting_.empty() ? std::nullopt : relayAddress();
  if (!address) {
    return;
  }
  for (const auto& [time, done] : std::exchange(waiting_, {})) {
    node_->invite({*address}, time, done);
  }
}

void NodeThread::tell(std::function<void(Node&)> task) {
  inbox_->add(std::move(task));
}

} // namespace app
