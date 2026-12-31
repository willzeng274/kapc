#include "permissions.hpp"

#include <journal/journal.hpp>

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

namespace ui {
namespace {

using namespace std::chrono_literals;
using desktop::Permission;

constexpr auto kLookEvery = 1s;
// macOS also refuses for a moment, for example right after the start.
constexpr int kRefusedInARow = 5;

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
  const auto needs = desktop::needs();
  const auto network =
      std::ranges::find(needs, Permission::localNetwork, &desktop::Need::permission);
  const bool isAllowed = network == needs.end() || network->state == desktop::State::allowed;
  refused_ = isAllowed ? 0 : refused_ + 1;
  if (refused_ == 1) {
    journal::write("local_network_refused", {});
  }
  const bool reaches = refused_ < kRefusedInARow;
  if (std::exchange(reachesNetwork_, reaches) != reaches) {
    emit changed();
  }
  std::vector<Row> rows;
  for (const auto& need : needs) {
    rows.push_back(
        {QString::fromStdString(need.name),
         QString::fromStdString(need.state == desktop::State::impossible ? need.help : need.why),
         need.state == desktop::State::allowed, need.permission});
  }
#ifdef __APPLE__
  rows.push_back({tr("Virtual microphone"), tr("Lets others speak in the apps of this Mac"),
                  desktop::hasMicrophoneDevice(), std::nullopt});
#endif
  list_.set(rows);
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
  if (row < 0 || row >= list_.rowCount()) {
    return;
  }
  if (const auto permission = list_.rows()[static_cast<std::size_t>(row)].permission) {
    desktop::isAllowed(*permission) ? desktop::openSettings(*permission)
                                    : desktop::ask(*permission);
  } else if (!desktop::hasMicrophoneDevice()) {
    desktop::installMicrophoneDevice();
  }
  look();
}

void Permissions::openNetworkSettings() {
  desktop::openSettings(Permission::localNetwork);
}

} // namespace ui
