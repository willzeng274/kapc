#pragma once

#include <mutex>
#include <optional>
#include <utility>

namespace desktop {

// macOS hides the pointer while someone types, until the mouse moves. It does not count moves that
// come from a program, such as those of another computer, and then says forever that it is hidden.
// So it only counts as hidden until it is somewhere else. A program that hides it all the time
// looks the same, and there it is better to see one too many than none.
class HiddenPointer {
public:
  bool isHidden(const bool saysHidden, const double x, const double y) {
    const std::scoped_lock lock{mutex_};
    const std::pair place{x, y};
    if (!saysHidden) {
      hidAt_.reset();
    } else if (!hidAt_) {
      hidAt_ = place;
    }
    return hidAt_ == place;
  }

private:
  std::mutex mutex_;
  std::optional<std::pair<double, double>> hidAt_;
};

} // namespace desktop
