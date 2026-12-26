#include "permissions.hpp"

#include <desktop/permission.hpp>

#include <chrono>
#include <utility>

namespace ui {
namespace {

using namespace std::chrono_literals;
using desktop::Permission;

constexpr auto kLookEvery = 1s;

// In the order of the list. The last one is the microphone device.
constexpr Permission kPermissions[]{Permission::useInput, Permission::seeScreen,
                                    Permission::localNetwork, Permission::microphone};

} // namespace

Permissions::Permissions(QObject* const parent)
    : QObject{parent},
      list_{{{"name", [](const auto& row) { return row.name; }},
             {"why", [](const auto& row) { return row.why; }},
             {"allowed", [](const auto& row) { return row.isAllowed; }}},
            [](const auto& one, const auto& other) { return one.name == other.name; }} {
  timer_.setInterval(kLookEvery);
  connect(&timer_, &QTimer::timeout, this, &Permissions::look);
  timer_.start();
  look();
}

void Permissions::look() {
#ifdef __APPLE__ // Others do not ask.
  const bool reaches = desktop::isAllowed(Permission::localNetwork);
  if (std::exchange(reachesNetwork_, reaches) != reaches) {
    emit changed();
  }
  list_.set({{tr("Accessibility"), tr("Lets other devices use the mouse and keyboard of this Mac"),
              desktop::isAllowed(kPermissions[0])},
             {tr("Screen Recording"), tr("Lets other devices see and hear this Mac"),
              desktop::isAllowed(kPermissions[1])},
             {tr("Local Network"), tr("Lets kapc reach the devices around you"), reaches},
             {tr("Microphone"), tr("Lets you speak on other devices"),
              desktop::isAllowed(kPermissions[3])},
             {tr("Virtual microphone"), tr("Lets others speak in the apps of this Mac"),
              desktop::hasMicrophoneDevice()}});
#endif
  if (const bool starts = desktop::startsAtLogin(); starts != startsAtLogin_) {
    startsAtLogin_ = starts;
    emit changed();
  }
}

void Permissions::setStartsAtLogin(const bool on) {
  desktop::setStartsAtLogin(on);
  look();
}

void Permissions::ask(const int row) {
  if (row >= 0 && row < static_cast<int>(std::size(kPermissions))) {
    const auto permission = kPermissions[row];
    desktop::isAllowed(permission) ? desktop::openSettings(permission) : desktop::ask(permission);
  } else if (!desktop::hasMicrophoneDevice()) {
    desktop::installMicrophoneDevice();
  }
  look();
}

void Permissions::openNetworkSettings() {
  desktop::openSettings(Permission::localNetwork);
}

} // namespace ui
