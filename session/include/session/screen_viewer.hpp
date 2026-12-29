#pragma once

#include <net/link.hpp>
#include <video/receiver.hpp>
#include <video/screen.hpp>
#include <video/sender.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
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
  bool drawsPointer{};       // Here, and not in the pictures.
  bool operator==(const Wish&) const = default;
};

// Why the other computer has no picture of its screen.
enum class Dark : std::uint8_t { no, notAllowed, failed };

struct ViewerStatistics {
  video::Size size{};
  int pictures{};      // In the last second.
  std::size_t bytes{}; // In the last second.
  std::chrono::microseconds decoding{};
  bool inHardware{};
  // How long a recent picture took from the other screen to here.
  std::chrono::microseconds delay{};
  int room{}; // Kilobits per second that the other computer can send. 0 if it did not say.
  bool operator==(const ViewerStatistics&) const = default;
};

// Watches a screen of another computer.
class ScreenViewer {
public:
  // Both are called on another thread. wake means that it is time for update.
  ScreenViewer(std::function<void()> wake, std::function<void(video::Picture)> onPicture);

  // Of the other computer. Empty until it told.
  [[nodiscard]] const std::vector<video::Screen>& screens() const { return screens_; }

  [[nodiscard]] ViewerStatistics statistics(net::Time now) const;
  // Until the next picture.
  [[nodiscard]] Dark dark() const { return dark_; }

  void watch(const Wish& wish, net::Link& link);
  void stop(net::Link& link);
  // Asks to hear when all that came of the input so far can be seen here, because the screen did
  // not change for a while. Returns a number for settled.
  std::uint32_t askSettled(std::chrono::milliseconds calm, std::chrono::milliseconds most,
                           net::Link& link);
  // Whether the screen was calm, once everything up to that number was shown.
  [[nodiscard]] std::optional<bool> settled(std::uint32_t number) const;
  // False if the message is about something else.
  bool on(net::Stream stream, net::ByteView message, net::Time now);
  void update(net::Link& link);

private:
  std::function<void()> wake_;
  std::function<void(video::Picture)> onPicture_;
  std::vector<video::Screen> screens_;
  // What came in the last second.
  struct Arrived {
    net::Time at;
    std::size_t bytes{};
  };
  mutable std::mutex mutex_; // For these two.
  std::deque<Arrived> arrived_;
  ViewerStatistics statistics_;
  std::atomic<bool> wantsWhole_{};
  std::atomic<int> done_{}; // Frames, not told yet.
  std::atomic<int> left_{}; // Frames that are not done.
  // Of all frames since watch: how many came, and how many are shown or given up.
  std::uint64_t came_{};
  std::atomic<std::uint64_t> finished_{};
  struct Settling {
    std::uint32_t number{};
    bool calm{};
    std::uint64_t after{}; // So many frames.
  };
  std::optional<Settling> settled_; // The last that was told.
  std::uint32_t asked_{};
  Dark dark_{};
  std::uint32_t number_{}; // Of the last time that watch was called.
  std::optional<video::Receiver> receiver_;
};

} // namespace session
