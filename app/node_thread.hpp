#pragma once

#include "node.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

namespace app {

// Runs a node on its own thread. That is where it calls everything in its parts.
class NodeThread {
public:
  // Throws if another program uses the port.
  NodeThread(std::uint16_t port, Settings settings, Node::Talks talks, Node::Parts parts);
  ~NodeThread();
  NodeThread(const NodeThread&) = delete;
  NodeThread& operator=(const NodeThread&) = delete;

  // Calls it there soon, in the same order. From any thread.
  void tell(std::function<void(Node&)> task);

private:
  struct Inbox;
  std::shared_ptr<Inbox> inbox_;
  std::unique_ptr<Node> node_;
  std::atomic<bool> stopping_{};
  std::thread thread_;
};

} // namespace app
