#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>

namespace elements {

// Gives everything in a window a number that stays, so that someone can say what changed since
// the last time. Handle is how the system calls an element.
template <typename Handle, typename Hash = std::hash<Handle>, typename Same = std::equal_to<Handle>>
class Ids {
public:
  // Before a window is read again.
  void begin(const std::uint32_t window) {
    before_ = std::move(windows_[window]);
    now_ = &windows_[window];
    now_->clear();
  }
  // The same as last time if it was there. 0 if this window has it already.
  std::uint32_t add(const Handle& handle) {
    const auto known = before_.find(handle);
    const auto id = known == before_.end() ? ++last_ : known->second;
    return now_->try_emplace(handle, id).second ? id : 0;
  }
  // Nothing if it is gone.
  [[nodiscard]] const Handle* find(const std::uint32_t window, const std::uint32_t id) const {
    if (const auto all = windows_.find(window); all != windows_.end()) {
      for (const auto& [handle, each] : all->second) {
        if (each == id) {
          return &handle;
        }
      }
    }
    return nullptr;
  }

private:
  using All = std::unordered_map<Handle, std::uint32_t, Hash, Same>;
  std::map<std::uint32_t, All> windows_;
  All before_;
  All* now_{};
  std::uint32_t last_{};
};

// Where reading a window ends, although there is more.
class Limit {
public:
  [[nodiscard]] bool isReached(const std::size_t elements, const int depth) const {
    // More would take longer than anyone waits, and nobody reads it.
    constexpr std::size_t kMostElements = 3000;
    constexpr int kDeepest = 60;                // Of the stack, in case an app is in itself.
    constexpr std::chrono::seconds kLongest{3}; // An app can be slow, and the agent waits.
    return elements >= kMostElements || depth > kDeepest || Clock::now() - start_ > kLongest;
  }

private:
  using Clock = std::chrono::steady_clock;
  Clock::time_point start_{Clock::now()};
};

inline constexpr std::size_t kLongestText = 4000; // Letters in one name or value.

} // namespace elements
