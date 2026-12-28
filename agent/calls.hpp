#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace agent {

// Works on several messages at once, so that one that waits, for example for a command,
// holds up nobody else. Those in the same queue are done one after another, as they came.
class Calls {
public:
  // Gives the answer to a message, or nothing. Called on several threads.
  using Handle = std::function<void(const std::string& message)>;
  explicit Calls(Handle handle) : handle_{std::move(handle)} {}
  // Waits until everything is done.
  ~Calls();
  Calls(const Calls&) = delete;
  Calls& operator=(const Calls&) = delete;

  // Without a queue it starts at once. Waits while there is too much already.
  void add(std::string message, const std::string& queue = {});

private:
  void start(std::function<void()> work);

  const Handle handle_;
  std::mutex mutex_;                                      // For the next two.
  std::map<std::string, std::deque<std::string>> queues_; // Those that someone works on.
  int threads_{};
  std::condition_variable changed_;
};

} // namespace agent
