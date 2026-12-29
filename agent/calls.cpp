#include "calls.hpp"

#include <journal/guard.hpp>

#include <thread>
#include <utility>

namespace agent {
namespace {

// No agent does more at once on purpose.
constexpr int kMostThreads = 64;

} // namespace

Calls::~Calls() {
  std::unique_lock lock{mutex_};
  changed_.wait(lock, [&] { return threads_ == 0; });
}

// The lock has to be held.
void Calls::start(std::function<void()> work) {
  ++threads_;
  std::thread{[this, work = std::move(work)] {
    journal::guard("call", work);
    const std::scoped_lock lock{mutex_};
    --threads_;
    changed_.notify_all(); // With the lock, because this may be gone right after.
  }}.detach();
}

void Calls::add(std::string message, const std::string& queue) {
  std::unique_lock lock{mutex_};
  changed_.wait(lock, [&] { return threads_ < kMostThreads; });
  if (queue.empty()) {
    return start([this, message = std::move(message)] { handle_(message); });
  }
  const auto [found, isNew] = queues_.try_emplace(queue);
  found->second.push_back(std::move(message));
  if (!isNew) {
    return; // Whoever works on it gets there.
  }
  start([this, queue] {
    std::unique_lock inner{mutex_};
    for (auto& waiting = queues_[queue]; !waiting.empty();) {
      const auto next = std::move(waiting.front());
      waiting.pop_front();
      inner.unlock();
      handle_(next);
      inner.lock();
    }
    queues_.erase(queue);
  });
}

} // namespace agent
