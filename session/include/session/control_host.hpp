#pragma once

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

  explicit ControlHost(Make make = input::Injector::make) : make_{std::move(make)} {}

  void setScreens(std::vector<video::Screen> screens) { screens_ = std::move(screens); }
  [[nodiscard]] bool isControlled() const { return injector_.has_value(); }
  // Lets go of everything.
  void stop() { injector_.reset(); }
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link);

private:
  Make make_;
  std::vector<video::Screen> screens_;
  std::optional<input::Injector> injector_;
};

} // namespace session
