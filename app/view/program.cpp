#include "program.hpp"

#include "../here.hpp"

#include <algorithm>
#include <functional>
#include <set>

namespace view {
namespace {

Device::Question toQuestion(const app::Question::What what) {
  switch (what) {
  case app::Question::What::use:
    return Device::Question::Use;
  case app::Question::What::screen:
    return Device::Question::Screen;
  case app::Question::What::input:
    return Device::Question::Input;
  case app::Question::What::share:
    return Device::Question::Share;
  case app::Question::What::shell:
    return Device::Question::Shell;
  case app::Question::What::port:
    return Device::Question::Port;
  }
  return Device::Question::Nothing;
}

const std::vector<Rows<Device*>::Role> kDevice{
    {"device", [](Device* const device) { return QVariant::fromValue(device); }},
    {"onlyUses", [](const Device* const device) { return device->onlyUses(); }}};

bool isSameDevice(const Device* const one, const Device* const other) {
  return one == other;
}

QString toText(const app::Notice& notice) {
  const auto name = QString::fromStdString(notice.computer);
  switch (notice.what) {
  case app::Notice::What::noAnswer:
    return Program::tr("%1 is not answering. Check that kapc is open there.").arg(name);
  case app::Notice::What::itself:
    return "That is this computer. Open the invitation on the other one.";
  case app::Notice::What::notPaired:
    return Program::tr("%1 was not paired. The code was wrong, or pairing was cancelled.")
        .arg(name.isEmpty() ? Program::tr("The device") : name);
  case app::Notice::What::forgotten:
    return Program::tr("%1 removed this device. Pair again to connect.").arg(name);
  case app::Notice::What::refused:
    return Program::tr("%1 declined the session").arg(name);
  case app::Notice::What::ended:
    return Program::tr("%1 ended the session").arg(name);
  case app::Notice::What::said:
    return Program::tr("New message from %1").arg(name);
  case app::Notice::What::offered:
    return Program::tr("%1 wants to send you a file").arg(name);
  case app::Notice::What::notSent:
    return Program::tr("The file could not be sent to %1. Try again when it is connected.")
        .arg(name);
  case app::Notice::What::runs:
    return Program::tr("%1 runs: %2").arg(name, QString::fromStdString(notice.command));
  case app::Notice::What::opened:
    return Program::tr("Port %1 leads to %2 now").arg(notice.port).arg(name);
  case app::Notice::What::hung:
    return Program::tr("The connection hung. What you typed arrived, but your clicks did not.");
  case app::Notice::What::declinedCall:
    return Program::tr("%1 declined the call").arg(name);
  case app::Notice::What::noAnswerToCall:
    return Program::tr("%1 did not answer the call").arg(name);
  case app::Notice::What::missedCall:
    return Program::tr("You missed a call from %1").arg(name);
  case app::Notice::What::mutedInCall:
    return Program::tr("Someone in the call muted you");
  }
  return {};
}

} // namespace

Program::Program(Tell tell, QObject* const parent)
    : QObject{parent}, tell_{std::move(tell)}, preferences_{tell_}, call_{tell_},
      devices_{kDevice, isSameDevice}, users_{kDevice, isSameDevice},
      nearby_{{{"name", [](const auto& near) { return near.name; }},
               {"inTailnet", [](const auto& near) { return !near.address.isEmpty(); }}},
              [](const auto& one, const auto& other) {
                return one.key == other.key && one.address == other.address;
              }} {}
Program::~Program() = default;

void Program::set(const app::View& view) {
  preferences_.set(view.settings);
  std::vector<Device*> devices;
  std::vector<Device*> users;
  bool isActive = false;
  strangers_.clear();
  question_ = questions_.next(view);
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
    isActive |= device->isActive();
    used = computer.use && used == nullptr ? device : used;
    const bool asks = question_ && question_->key == computer.key;
    device->setQuestion(asks ? toQuestion(question_->what) : Device::Question::Nothing);
    asking = asks ? device : asking;
    pairing = device->pairing() != Device::Pairing::None && pairing == nullptr ? device : pairing;
  }
  call_.set(view.call, [&](const net::Key& key) {
    const auto found = all_.find(key);
    return found == all_.end() ? nullptr : found->second;
  });
  for (const auto& [key, device] : all_) {
    device->setCall(call_.isWith(key), call_.isCalling(key));
  }
  std::ranges::stable_partition(devices, std::not_fn(&Device::onlyUses));
  devices_.set(devices);
  users_.set(users);
  updateNearby();
  const bool isUsed = !users.empty();
  if (used != used_ || isUsed != isUsed_ || asking != asking_ || pairing != pairing_ ||
      view.isClosed != isStopped_ || isActive != isActive_) {
    isActive_ = isActive;
    isStopped_ = view.isClosed;
    used_ = used;
    isUsed_ = isUsed;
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

void Program::show(const net::Key& key, const video::Picture& picture) {
  if (const auto device = all_.find(key); device != all_.end()) {
    device->second->show(picture);
  }
}

void Program::setTailnet(const std::vector<TailnetComputer>& computers) {
  if (tailnet_ != computers) {
    tailnet_ = computers;
    updateNearby();
    emit tailnetChanged();
  }
}

QVariantList Program::tailnet() const {
  QVariantList result;
  for (const auto& computer : tailnet_) {
    result.append(QVariantMap{{QStringLiteral("name"), computer.name},
                              {QStringLiteral("online"), computer.isOnline},
                              {QStringLiteral("addresses"), computer.addresses}});
  }
  return result;
}

void Program::updateNearby() {
  // One can be found in both ways. Tailscale names it after itself, in small letters.
  std::set<QString> listed;
  std::vector<Near> near;
  for (const auto* const device : strangers_) {
    listed.insert(device->name().toLower());
    near.push_back({.key = device->key(), .address = {}, .name = device->name()});
  }
  for (const auto& known : preferences_.settings().known) {
    listed.insert(QString::fromStdString(known.name).toLower());
    for (const auto& address : known.addresses) {
      listed.insert(QString::fromStdString(address));
    }
  }
  for (const auto& computer : tailnet_) {
    if (computer.isOnline && !listed.contains(computer.name.toLower()) &&
        std::ranges::none_of(computer.addresses,
                             [&](const auto& address) { return listed.contains(address); })) {
      near.push_back({.key = {}, .address = computer.addresses.first(), .name = computer.name});
    }
  }
  nearby_.set(near);
}

void Program::tell(const app::Notice& notice) {
  using What = app::Notice::What;
  const auto device = all_.find(notice.key);
  const bool isTalk = notice.what == What::said;
  const bool isFile = notice.what == What::offered;
  const auto kind = isTalk                       ? MessageKind::Talk
                    : isFile                     ? MessageKind::File
                    : notice.what == What::ended ? MessageKind::Info
                                                 : MessageKind::Problem;
  say(toText(notice), kind, (isTalk || isFile) && device != all_.end() ? device->second : nullptr);
}

void Program::say(const QString& message, const MessageKind kind, Device* const from) {
  message_ = message;
  messageKeys_.clear();
  messageKind_ = kind;
  messageFrom_ = from;
  emit messageChanged(); // Also for the same one again, which deserves its full time.
}

void Program::explain(const app::Action action, const QString& what) {
  message_ = what;
  messageKeys_ = preferences_.shortcuts().value(static_cast<int>(action));
  messageKind_ = MessageKind::Info;
  messageFrom_ = nullptr;
  emit messageChanged();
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

void Program::setStopped(const bool on) {
  tell_([on](app::Node& node) { node.close(on); });
  say(on ? tr("Stopped. Nobody can use this computer now.")
         : tr("Others can use this computer again."));
}

bool Program::toggleInput() {
  const auto& users = users_.rows();
  if (users.empty()) {
    return false;
  }
  const bool keeps = !std::ranges::all_of(users, &Device::keepsInput);
  for (auto* const user : users) {
    user->setKeepsInput(keeps);
  }
  say(keeps ? tr("Only you can use the mouse and keyboard now.")
            : tr("Others can use the mouse and keyboard again."));
  return true;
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
    if (used_ != nullptr && used_->holdsMouse()) {
      used_->setHoldsMouse(false); // First of all, everyone gets their own mouse back.
    } else if (used_ != nullptr) {
      used_->drive(!used_->isDriven());
    } else {
      return toggleInput();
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
      used_->state() == Device::State::Stopped ? used_->start() : used_->stop();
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

void Program::look(const bool active) {
  tell_([active](app::Node& node) { node.look(active); });
  if (active) {
    emit lookAsked();
  }
}

void Program::pair(const QString& text) {
  const auto written = text.trimmed().toStdString();
  if (const auto invitation = session::toInvitation(written)) {
    const auto ours = app::relayForOthers(preferences_.settings().relay);
    if (!invitation->relay.empty() && invitation->relay != ours) {
      return say(tr("This invitation needs the relay %1. Enter it in the settings under Relay for "
                    "invitations, and paste the invitation again.")
                     .arg(QString::fromStdString(invitation->relay)),
                 MessageKind::Problem);
    }
    tell_([invitation = *invitation](app::Node& node) { node.join(invitation); });
  } else if (written.starts_with(session::kInvitationStart)) {
    say(tr("This invitation is not complete. Copy all of it."), MessageKind::Problem);
  } else if (!written.empty()) {
    tell_([written](app::Node& node) { node.pair(written); });
  }
}

void Program::answer(const bool allowed) {
  if (!question_) {
    return;
  }
  const auto question = *std::exchange(question_, {});
  if (!allowed) {
    questions_.decline(question);
  }
  tell_([question, allowed](app::Node& node) {
    allowed ? app::Questions::allow(node, question, false) : app::Questions::refuse(node, question);
  });
  asking_->setQuestion(Device::Question::Nothing);
  asking_ = nullptr;
  emit changed();
}

void Program::pairNearby(const int row) {
  if (row < 0 || static_cast<std::size_t>(row) >= nearby_.rows().size()) {
    return;
  }
  const auto& near = nearby_.rows()[static_cast<std::size_t>(row)];
  if (!near.address.isEmpty()) {
    pair(near.address);
  } else {
    tell_([key = near.key](app::Node& node) { node.pair(key); });
  }
}

} // namespace view
