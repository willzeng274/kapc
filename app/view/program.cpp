#include "program.hpp"

#include <algorithm>
#include <chrono>
#include <set>

namespace view {
namespace {

using namespace std::chrono_literals;

constexpr auto kReadMessage = 5s;

const std::vector<Rows<Device*>::Role> kDevice{
    {"device", [](Device* const device) { return QVariant::fromValue(device); }}};

bool isSameDevice(const Device* const one, const Device* const other) {
  return one == other;
}

QString toText(const app::Notice& notice) {
  const auto name = QString::fromStdString(notice.computer);
  switch (notice.what) {
  case app::Notice::What::noAnswer:
    return Program::tr("%1 does not answer.").arg(name);
  case app::Notice::What::notPaired:
    return Program::tr("%1 was not paired.").arg(name.isEmpty() ? Program::tr("The device") : name);
  case app::Notice::What::forgotten:
    return Program::tr("%1 is not paired with this device any more.").arg(name);
  case app::Notice::What::refused:
    return Program::tr("%1 declined.").arg(name);
  case app::Notice::What::ended:
    return Program::tr("%1 ended the session.").arg(name);
  case app::Notice::What::said:
    return Program::tr("New message from %1.").arg(name);
  case app::Notice::What::offered:
    return Program::tr("%1 sent a file. Open Messages to respond.").arg(name);
  case app::Notice::What::notSent:
    return Program::tr("The file cannot be sent to %1 now.").arg(name);
  }
  return {};
}

} // namespace

Program::Program(Tell tell, QObject* const parent)
    : QObject{parent}, tell_{std::move(tell)}, preferences_{tell_}, devices_{kDevice, isSameDevice},
      users_{kDevice, isSameDevice},
      nearby_{{{"name", [](const auto& near) { return near.name; }},
               {"address", [](const auto& near) { return near.address; }},
               {"inTailnet", [](const auto& near) { return near.inTailnet; }},
               {"online", [](const auto& near) { return near.isOnline; }}},
              [](const auto& one, const auto& other) {
                return one.key == other.key && one.address == other.address;
              }} {
  messageTimer_.setSingleShot(true);
  messageTimer_.setInterval(kReadMessage);
  connect(&messageTimer_, &QTimer::timeout, this, [this] { say({}); });
}
Program::~Program() = default;

void Program::set(const app::View& view) {
  preferences_.set(view.settings);
  std::vector<Device*> devices;
  std::vector<Device*> users;
  strangers_.clear();
  Device* used = nullptr;
  Device* asking = nullptr;
  Device* pairing = nullptr;
  std::set<net::Key> present;
  for (const auto& computer : view.computers) {
    present.insert(computer.key);
    auto*& device = all_[computer.key];
    if (device == nullptr) {
      device = new Device{tell_, computer.key, this};
    }
    device->set(computer, view.settings);
    if (computer.known) {
      devices.push_back(device);
    } else if (computer.nearby) {
      strangers_.push_back(device);
    }
    if (device->usesUs()) {
      users.push_back(device);
    }
    used = computer.use && used == nullptr ? device : used;
    asking = device->asks() && asking == nullptr ? device : asking;
    pairing = device->pairing() != Device::Pairing::none && pairing == nullptr ? device : pairing;
  }
  devices_.set(devices);
  users_.set(users);
  updateNearby();
  if (used != used_ || asking != asking_ || pairing != pairing_) {
    used_ = used;
    asking_ = asking;
    pairing_ = pairing;
    emit changed();
  }
  // QML may still use one until it has seen that it is gone.
  std::erase_if(all_, [&](const auto& entry) {
    if (present.contains(entry.first)) {
      return false;
    }
    entry.second->deleteLater();
    return true;
  });
}

void Program::setTailnet(const std::vector<TailnetComputer>& computers) {
  tailnet_ = computers;
  updateNearby();
}

void Program::updateNearby() {
  std::set<QString> listed; // One can be found in both ways.
  std::vector<Near> near;
  for (const auto* const device : strangers_) {
    listed.insert(device->address());
    near.push_back({.key = device->key(), .name = device->name(), .address = device->address()});
  }
  for (const auto& known : preferences_.settings().known) {
    for (const auto& address : known.addresses) {
      listed.insert(QString::fromStdString(address));
    }
  }
  for (const auto& computer : tailnet_) {
    if (!listed.contains(computer.address) && !listed.contains(computer.host)) {
      near.push_back({.key = {},
                      .name = computer.name,
                      .address = computer.address,
                      .inTailnet = true,
                      .isOnline = computer.isOnline});
    }
  }
  nearby_.set(near);
}

void Program::tell(const app::Notice& notice) {
  say(toText(notice));
}

void Program::say(const QString& message) {
  message.isEmpty() ? messageTimer_.stop() : messageTimer_.start();
  if (message != message_) {
    message_ = message;
    emit messageChanged();
  }
}

QString Program::whyNotClose() const {
  if (used_ != nullptr || asking_ != nullptr || !users_.rows().empty()) {
    return tr("End or decline the current session before closing kapc.");
  }
  if (pairing_ != nullptr) {
    return tr("Finish or cancel pairing before closing kapc.");
  }
  return {};
}

bool Program::act(const app::Action action) {
  auto* const user = users_.rows().empty() ? nullptr : users_.rows().front();
  switch (action) {
  case app::Action::fullScreen:
    emit fullScreenAsked();
    return used_ != nullptr;
  case app::Action::talk:
    emit talkAsked();
    return used_ != nullptr || user != nullptr;
  case app::Action::stream:
    emit streamAsked();
    return used_ != nullptr;
  case app::Action::control:
    if (used_ != nullptr) {
      used_->setControls(!used_->controls());
    } else if (user != nullptr) {
      user->takeBack();
    }
    break;
  case app::Action::pause:
    if (used_ != nullptr) {
      used_->setPaused(!used_->isPaused());
    } else if (user != nullptr) {
      user->setHeldBack(!user->isHeldBack());
    }
    break;
  case app::Action::show:
    if (used_ != nullptr) {
      used_->state() == Device::State::stopped ? used_->start() : used_->stop();
    } else if (user != nullptr) {
      user->stopShowing();
    }
    break;
  case app::Action::end:
    if (used_ != nullptr) {
      used_->end();
    } else if (user != nullptr) {
      user->end();
    }
    break;
  case app::Action::clipboard:
    if (used_ != nullptr) {
      used_->setClipboard(!used_->clipboard());
    }
    return used_ != nullptr;
  }
  return used_ != nullptr || user != nullptr;
}

void Program::look() {
  tell_([](app::Node& node) { node.look(); });
  emit lookAsked();
}

void Program::pair(const QString& address) {
  if (const auto text = address.trimmed().toStdString(); !text.empty()) {
    tell_([text](app::Node& node) { node.pair(text); });
  }
}

void Program::pairNearby(const int row) {
  if (row < 0 || static_cast<std::size_t>(row) >= nearby_.rows().size()) {
    return;
  }
  const auto& near = nearby_.rows()[static_cast<std::size_t>(row)];
  if (near.inTailnet) {
    pair(near.address);
  } else {
    tell_([key = near.key](app::Node& node) { node.pair(key); });
  }
}

} // namespace view
