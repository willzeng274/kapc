#include "desk.hpp"

#include <desktop/permission.hpp>
#include <journal/journal.hpp>

#include <algorithm>
#include <utility>

namespace app {
namespace {

using namespace std::chrono_literals;

// Such as screens, the battery and the lock. Someone sees them change, but does not wait for it.
constexpr auto kLookAfterDesktop = 1000ms;
// Nobody goes to the other computer and pastes faster than this. macOS does not say that something
// was copied, so it has to be asked.
constexpr auto kLookAfterClipboard = 200ms;
// People walk around with a computer, but rarely. It is only for a hint, and asking can take long.
constexpr auto kLookAfterWifi = 30s;

} // namespace

Desk::Desk(NodeThread& node, Screens screens) : node_{node}, findScreens_{std::move(screens)} {}

void Desk::set(const View& view) {
  wantsScreen_ = view.settings.virtualScreen;
  isExpected_ = std::ranges::any_of(view.settings.known, &Known::wantsUsAwake);
  isUsing_ = std::ranges::any_of(view.computers, [](const auto& each) { return !!each.use; });
  isUsed_ = std::ranges::any_of(
      view.computers, [](const auto& each) { return each.theirs == session::Access::allowed; });
}

std::chrono::milliseconds Desk::look() {
  // Only then does anyone want to know what is copied.
  const bool isSharing = isUsed_ || isUsing_;
  if (isSharing) {
    if (auto content = clipboard_.changed()) {
      node_.tell([content = std::move(*content)](Node& node) { node.sendCopied(content); });
    }
  }
  const auto next = isSharing ? kLookAfterClipboard : kLookAfterDesktop;
  const auto now = net::Clock::now();
  if (now < lookAtDesktopAt_) {
    return next;
  }
  lookAtDesktopAt_ = now + kLookAfterDesktop;

  const auto awake = isUsed_ || isExpected_ ? std::optional{isUsed_} : std::nullopt;
  if (awake != awakeWithScreen_) {
    awakeWithScreen_ = awake;
    awake_ = awake ? std::make_unique<desktop::StayAwake>(*awake) : nullptr;
  }
  const bool needsScreen = wantsScreen_ && !desktop::hasMonitor();
  if (needsScreen != (virtualScreen_ != nullptr)) {
    virtualScreen_ = needsScreen ? std::make_unique<desktop::VirtualScreen>() : nullptr;
  }
  if (auto screens = findScreens_(); screens != screens_) {
    screens_ = screens;
    node_.tell([screens = std::move(screens)](Node& node) { node.setScreens(screens); });
  }
  using desktop::Permission;
  Condition condition{.status = desktop::currentStatus(),
                      .seesScreen = desktop::isAllowed(Permission::seeScreen),
                      .usesInput = desktop::isAllowed(Permission::useInput)};
  if (condition != condition_) {
    condition_ = condition;
    node_.tell([condition = std::move(condition)](Node& node) {
      node.setStatus(condition.status, condition.seesScreen, condition.usesInput);
    });
  }
  if (isSharing) {
    lookAtWifi(now);
  }
  return next;
}

void Desk::lookAtWifi(const net::Time now) {
  if (wifi_.valid() && wifi_.wait_for(0s) == std::future_status::ready) {
    const auto wifi = wifi_.get();
    constexpr int kSlow = 2; // 2.4 GHz, which everything else at home uses as well.
    node_.tell(
        [isSlow = wifi && wifi->gigahertz == kSlow](Node& node) { node.setSlowWifi(isSlow); });
    if (wifi && journal::isDetailed()) {
      journal::write("wifi", {{"channel", wifi->channel},
                              {"ghz", wifi->gigahertz},
                              {"signal_dbm", wifi->signal},
                              {"noise_dbm", wifi->noise},
                              {"mbps", wifi->megabits}});
    }
  }
  if (!wifi_.valid() && now >= lookAtWifiAt_) {
    lookAtWifiAt_ = now + kLookAfterWifi;
    wifi_ = std::async(std::launch::async, desktop::currentWifi); // The system can take its time.
  }
}

} // namespace app
