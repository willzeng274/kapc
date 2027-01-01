#pragma once

#include "node_thread.hpp"

#include <attached/devices.hpp>
#include <clipboard/clipboard.hpp>
#include <desktop/power.hpp>
#include <desktop/status.hpp>
#include <desktop/virtual_screen.hpp>
#include <desktop/wifi.hpp>
#include <video/screen.hpp>

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <vector>

namespace app {

// Shows and uses phones that are connected to this computer like its own screens.
[[nodiscard]] session::Session::Parts
withAttached(session::Session::Parts parts, const std::shared_ptr<attached::Devices>& attached);

// What this computer does for the others besides talking to them: it stays awake, has
// a screen, and shares what is copied. For the thread that handles events of the system.
class Desk {
public:
  using Screens = std::function<std::vector<video::Screen>()>;
  explicit Desk(NodeThread& node, Screens screens = video::screens,
                std::shared_ptr<attached::Devices> attached = nullptr);

  void set(const View& view);
  // Neither screens nor macOS's clipboard tell when they change. Returns when to look again.
  std::chrono::milliseconds look();
  void write(const clipboard::Content& content) { clipboard_.write(content); }

private:
  void lookAtWifi(net::Time now);

  NodeThread& node_;
  const Screens findScreens_;
  const std::shared_ptr<attached::Devices> attached_;
  bool wantsScreen_{};
  bool sharesPhones_{};
  bool isUsed_{};     // By another computer.
  bool isUsing_{};    // Another computer.
  bool isExpected_{}; // Another computer wants to be able to reach this one.

  clipboard::Clipboard clipboard_;
  std::optional<bool> awakeWithScreen_;
  std::unique_ptr<desktop::StayAwake> awake_;
  std::unique_ptr<desktop::VirtualScreen> virtualScreen_;
  std::vector<video::Screen> screens_;
  struct Condition {
    desktop::Status status;
    bool seesScreen{};
    bool usesInput{};
    bool operator==(const Condition&) const = default;
  };
  std::optional<Condition> condition_;
  net::Time lookAtDesktopAt_{};
  net::Time lookAtWifiAt_{};
  std::future<std::optional<desktop::Wifi>> wifi_; // Ends before the rest does.
};

} // namespace app
