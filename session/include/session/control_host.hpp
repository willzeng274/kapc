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
  // Lets go of everything.
  void stop() {
    isWanted_ = false;
    injector_.reset();
  }
  // The same until it goes on.
  void pause(bool on, net::Link& link);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  void start(net::Link& link);

  Make make_;
  Look look_;
  std::optional<desktop::Pointer> pointer_;
  net::Time lookAt_{};
  std::vector<video::Screen> screens_;
  bool isWanted_{};
  bool isPaused_{};
  std::optional<input::Injector> injector_;
};

} // namespace session
