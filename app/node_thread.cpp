#include "node_thread.hpp"

#include <net/tailnet_wire.hpp>

#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace app {
namespace {

constexpr auto kWaitForPort = std::chrono::seconds{3};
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
  return std::make_unique<net::TailnetWire>(std::make_unique<net::Socket>(std::move(*socket)));
}

} // namespace

// Lives on while a name is still being looked up.
struct NodeThread::Inbox {
  using Task = std::function<void(Node&)>;

  std::mutex mutex;
  std::vector<Task> tasks;
  Node* node{}; // Nothing once it is gone.

  void add(Task task) {
    const std::lock_guard lock{mutex};
    if (node != nullptr) {
      tasks.push_back(std::move(task));
      node->wake();
    }
  }
  std::vector<Task> take() {
    const std::lock_guard lock{mutex};
    return std::exchange(tasks, {});
  }
};

NodeThread::NodeThread(const std::uint16_t port, Settings settings, Node::Talks talks,
                       Node::Parts parts)
    : inbox_{std::make_shared<Inbox>()} {
  parts.lookUp = [inbox = inbox_](const std::string& host, const std::uint16_t to,
                                  Node::Parts::Done done) {
    std::thread{[inbox, host, to, done = std::move(done)] {
      inbox->add([done, addresses = net::lookUp(host, to)](Node&) { done(addresses); });
    }}.detach();
  };
  node_ =
      std::make_unique<Node>(open(port), std::move(settings), std::move(talks), std::move(parts));
  inbox_->node = node_.get();
  thread_ = std::thread{[this] {
    while (!stopping_) {
      for (const auto& task : inbox_->take()) {
        task(*node_);
      }
      node_->run();
    }
    node_->sayGoodbye();
  }};
}

NodeThread::~NodeThread() {
  stopping_ = true;
  {
    const std::lock_guard lock{inbox_->mutex};
    inbox_->node = nullptr;
    node_->wake();
  }
  thread_.join();
}

void NodeThread::tell(std::function<void(Node&)> task) {
  inbox_->add(std::move(task));
}

} // namespace app
