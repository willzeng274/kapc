#include "updates.hpp"

#include <journal/journal.hpp>

#include <chrono>
#include <utility>

namespace ui {

void Updates::install(std::function<void()> restart) {
  using namespace std::chrono_literals;
  journal::write("update_ready");
  restart_ = std::move(restart);
  connect(&timer_, &QTimer::timeout, this, [this] {
    if (isIdle_()) {
      timer_.stop();
      restart_();
    }
  });
  timer_.start(10s);
}

} // namespace ui
