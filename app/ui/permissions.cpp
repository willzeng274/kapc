#include "permissions.hpp"

#include <desktop/permission.hpp>

#include <chrono>

namespace ui {
namespace {

using namespace std::chrono_literals;
using desktop::Permission;

constexpr auto kLookEvery = 1s;

// In the order of the list. The last one is the microphone device.
constexpr Permission kPermissions[]{Permission::useInput, Permission::seeScreen,
                                    Permission::microphone};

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
  list_.set(
      {{tr("Accessibility"), tr("To use the mouse and keyboard of this Mac"),
        desktop::isAllowed(kPermissions[0])},
       {tr("Screen Recording"), tr("To show this Mac on other devices, with its sound"),
        desktop::isAllowed(kPermissions[1])},
       {tr("Microphone"), tr("To speak on other devices"), desktop::isAllowed(kPermissions[2])},
       {tr("Microphone device"), tr("So that others can speak on this Mac"),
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
    desktop::ask(kPermissions[row]);
  } else {
    desktop::installMicrophoneDevice();
  }
  look();
}

} // namespace ui
