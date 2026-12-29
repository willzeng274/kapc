#pragma once

#include <net/wire.hpp>

#include <functional>
#include <future>

namespace kaplet {

// Gets new versions by itself, while nobody uses this computer.
class Updater {
public:
  using Write = std::function<void(const std::string& line)>;
  explicit Updater(Write write) : write_{std::move(write)} {}
  // Call it again and again. True once a newer version is in place and it is time to start it.
  [[nodiscard]] bool look(bool isQuiet, net::Time now);

private:
  Write write_;
  net::Time lookAt_{};
  std::future<bool> looking_;
  bool isReady_{};
};

} // namespace kaplet
