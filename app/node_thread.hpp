#pragma once

#include "node.hpp"

#include <net/relay_wire.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace app {

// Runs a node on its own thread. That is where it calls everything in its parts.
class NodeThread {
public:
  // Throws if another program uses the port. With isCalled, others can reach it through the
  // relay at any time, and not only while it reaches them.
  NodeThread(std::uint16_t port, Settings settings, Node::Talks talks, Node::Parts parts,
             bool isCalled = false);
  ~NodeThread();
  NodeThread(const NodeThread&) = delete;
  NodeThread& operator=(const NodeThread&) = delete;

  // Calls it there soon, in the same order. From any thread.
  void tell(std::function<void(Node&)> task);
  // Its address at the relay, while it is connected there. From any thread.
  [[nodiscard]] std::optional<std::string> relayAddress() const;
  // Why it is not, once it was tried. From any thread.
  [[nodiscard]] std::optional<net::RelayWire::Problem> relayProblem() const {
    return relay_->problem();
  }
  // An invitation that works from anywhere. Called there once the relay answered.
  void inviteAnyone(std::chrono::seconds time, Node::Invited done);

private:
  struct Inbox;
  std::shared_ptr<Inbox> inbox_;
  void inviteWaiting();

  net::RelayWire* relay_{}; // Belongs to the node.
  bool isCalled_;
  // Only used on the thread.
  struct Waiting {
    std::chrono::seconds time{};
    Node::Invited done;
  };
  std::vector<Waiting> waiting_;
  std::unique_ptr<Node> node_;
  std::atomic<bool> stopping_{};
  std::thread thread_;
};

} // namespace app
