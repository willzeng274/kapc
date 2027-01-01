#pragma once

#include <input/injector.hpp>
#include <net/link.hpp>
#include <video/screen.hpp>

#include <deque>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace session {

// Lets another computer use the mouse and keyboard of this one.
class ControlHost {
public:
  using Make = std::function<std::optional<input::Injector>()>;

  // For a screen that is apart.
  using MakeApart = std::function<std::optional<input::Injector>(std::uint32_t screen)>;

  explicit ControlHost(Make make = input::Injector::make, MakeApart makeApart = {})
      : make_{std::move(make)}, makeApart_{std::move(makeApart)} {}

  void setScreens(std::vector<video::Screen> screens) { screens_ = std::move(screens); }
  [[nodiscard]] bool isControlled() const { return injector_.has_value(); }
  [[nodiscard]] bool isWanted() const { return isWanted_; }
  struct Allowed {
    bool mouse{true};
    bool keys{true};
    bool operator==(const Allowed&) const = default;
  };
  void allow(Allowed allowed, net::Link& link);
  // Whether the message is a use of the mouse or the keyboard.
  [[nodiscard]] static bool isUse(net::ByteView message);
  // Where the other computer moved the mouse last, and when. Nothing if it did not yet.
  [[nodiscard]] const std::optional<std::pair<double, double>>& place() const { return place_; }
  [[nodiscard]] net::Time movedAt() const { return movedAt_; }
  [[nodiscard]] std::uint32_t moves() const { return moves_; } // Since it took control.
  // When it last did anything here.
  [[nodiscard]] net::Time usedAt() const { return usedAt_; }
  // What came since the last call, and the longest time that it took from here to the other
  // computer and back, behind everything that waited to be sent.
  struct Lately {
    int used{};
    std::uint32_t clicksLeftOut{};
    std::chrono::microseconds longest{};
  };
  [[nodiscard]] Lately lately() { return std::exchange(lately_, {}); }
  // Until the next use.
  void letGoOfKeys();
  // Lets go of everything.
  void stop() {
    isWanted_ = false;
    letGo();
  }
  // The same until it goes on.
  void pause(bool on, net::Link& link);
  // The mouse and the keyboard are for what the other computer sees.
  void watch(std::uint32_t screen);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  void start(net::Link& link);
  void letGo() {
    injector_.reset();
    later_.clear();
    place_.reset();
  }
  enum class Used { no, yes, later };
  [[nodiscard]] Used use(net::ByteView message, net::Time now);
  [[nodiscard]] Used useNow(net::ByteView message, net::Time now);
  void useLater(net::Time now);
  [[nodiscard]] bool isAllowed(net::ByteView message) const;
  void tell(net::Link& link) const;
  // Nothing if this computer or its system does not allow it.
  [[nodiscard]] std::optional<input::Injector> make() const;
  // Someone can allow it or take that back at any time.
  void checkPermission(net::Link& link);

  // Lets go of everything when the other computer does not answer in time. Only an answer to the
  // newest check says that nothing is late any more.
  void checkInput(net::Link& link, net::Time now);
  // What came late. Keys count, in their order. Clicks were meant for a screen that looked
  // different, so they do not. False if the message is about something else.
  bool useLate(net::ByteView message, net::Time now);
  void pressAgain();
  std::uint64_t sequence_{};
  net::Time checkedAt_{};
  net::Time expires_{net::Time::max()};
  bool waiting_{};
  bool isLate_{};
  net::Time lateSince_{};
  std::vector<input::Key> letGo_; // Modifiers that may still be down over there.
  std::uint32_t clicksLeftOut_{};
  Lately lately_;

  std::optional<std::pair<double, double>> place_; // Of the mouse, on the desktop.
  net::Time movedAt_{net::Time::min()};
  std::uint32_t moves_{};
  net::Time settledAt_{}; // Before that, no button changes.
  net::Time usedAt_{net::Time::min()};
  std::deque<net::Bytes> later_; // What came since a button had to wait.

  Make make_;
  MakeApart makeApart_;
  std::optional<std::uint32_t> apart_; // The screen that is used, if it is one of these.
  net::Time checkPermissionAt_{};
  std::vector<video::Screen> screens_;
  Allowed allowed_;
  bool isWanted_{};
  bool isPaused_{};
  std::optional<input::Injector> injector_;
};

} // namespace session
