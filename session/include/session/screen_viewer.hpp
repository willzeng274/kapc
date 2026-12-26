#pragma once

#include <net/link.hpp>
#include <video/receiver.hpp>
#include <video/screen.hpp>
#include <video/sender.hpp>

#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <vector>

namespace session {

enum class Prefer : std::uint8_t { either = 1, sharp, fast };

// How to show a screen.
struct Wish {
  std::uint32_t screen{};
  video::Quality quality{};
  Prefer prefer{Prefer::either};
  std::uint32_t mostBytes{}; // In a second. 0 is as fast as the network allows.
  bool operator==(const Wish&) const = default;
};

// Watches a screen of another computer.
class ScreenViewer {
public:
  // Both are called on another thread. wake means that it is time for update.
  ScreenViewer(std::function<void()> wake, std::function<void(video::Picture)> onPicture);

  // Of the other computer. Empty until it told.
  [[nodiscard]] const std::vector<video::Screen>& screens() const { return screens_; }

  // How long a recent picture took from the other screen to here.
  [[nodiscard]] std::chrono::microseconds delay() const { return delay_; }

  void watch(const Wish& wish, net::Link& link);
  void stop(net::Link& link);
  // False if the message is about something else.
  bool on(net::Stream stream, net::ByteView message);
  void update(net::Link& link);

private:
  std::function<void()> wake_;
  std::function<void(video::Picture)> onPicture_;
  std::vector<video::Screen> screens_;
  std::chrono::microseconds delay_{};
  std::atomic<bool> wantsWhole_{};
  std::atomic<int> done_{}; // Frames, not told yet.
  std::uint32_t number_{};  // Of the last time that watch was called.
  std::optional<video::Receiver> receiver_;
};

} // namespace session
