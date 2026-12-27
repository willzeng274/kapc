#pragma once

#include <desktop/pointer.hpp>
#include <input/injector.hpp>
#include <net/link.hpp>
#include <video/screen.hpp>

#include <functional>
#include <optional>
#include <vector>

namespace session {

// Lets another computer use the mouse and keyboard of this one.
class ControlHost {
public:
  using Make = std::function<std::optional<input::Injector>()>;
  using Look = std::function<std::optional<desktop::Pointer>()>;

  explicit ControlHost(Make make = input::Injector::make, Look look = desktop::currentPointer)
      : make_{std::move(make)}, look_{std::move(look)} {}

  void setScreens(std::vector<video::Screen> screens) { screens_ = std::move(screens); }
  [[nodiscard]] bool isControlled() const { return injector_.has_value(); }
  [[nodiscard]] bool isWanted() const { return isWanted_; }
  void allow(bool on, net::Link& link);
  // Lets go of everything.
  void stop() {
    isWanted_ = false;
    injector_.reset();
  }
  // The same until it goes on.
  void pause(bool on, net::Link& link);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  void start(net::Link& link);
  // Nothing if this computer or its system does not allow it.
  [[nodiscard]] std::optional<input::Injector> make() const {
    return isAllowed_ ? make_() : std::nullopt;
  }
  // Someone can allow it or take that back at any time.
  void checkPermission(net::Link& link);

  // Only an answer to the current check can renew control. A late answer
  // must never let events queued during a disconnection through.
  void checkInput(net::Link& link, net::Time now);
  std::uint64_t sequence_{};
  net::Time checkedAt_{};
  net::Time expires_{net::Time::max()};
  bool waiting_{};
  bool blocked_{};

  Make make_;
  Look look_;
  std::optional<desktop::Pointer> pointer_;
  net::Time lookAt_{};
  net::Time checkPermissionAt_{};
  std::vector<video::Screen> screens_;
  bool isAllowed_{true};
  bool isWanted_{};
  bool isPaused_{};
  std::optional<input::Injector> injector_;
};

} // namespace session
