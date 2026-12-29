#include "updates.hpp"

#include <journal/journal.hpp>

#include <utility>

namespace ui {

void Updates::setReady(std::function<void()> restart) {
  journal::write("update_ready");
  restart_ = std::move(restart);
  emit changed();
}

void Updates::restart() {
  if (restart_) {
    journal::write("update_started");
    restart_();
  }
}

} // namespace ui
