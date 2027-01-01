#include "device.hpp"

#include <input/mouse_hold.hpp>
#include <net/tailnet_wire.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace view {
namespace {

using session::Access;

double milliseconds(const std::chrono::microseconds time) {
  return std::chrono::duration<double, std::milli>{time}.count();
}

std::filesystem::path toPath(const QUrl& url) {
  return url.toLocalFile().toStdU16String();
}

Device::File toState(const session::FileState state) {
  switch (state) {
  case session::FileState::offered:
    return Device::File::Offered;
  case session::FileState::moving:
    return Device::File::Moving;
  case session::FileState::waiting:
    return Device::File::Waiting;
  case session::FileState::done:
    return Device::File::Done;
  case session::FileState::declined:
    return Device::File::Declined;
  case session::FileState::cancelled:
    return Device::File::Cancelled;
  case session::FileState::failed:
    return Device::File::Failed;
  }
  return Device::File::Failed;
}

template <typename Value> std::optional<Value> orNothing(const int value) {
  return value == 0 ? std::nullopt : std::optional{static_cast<Value>(value)};
}

} // namespace

Device::Device(Tell tell, const net::Key& key, QObject* const parent)
    : QObject{parent}, tell_{std::move(tell)}, key_{key},
      talk_{{{"text", [](const auto& said) { return QString::fromStdString(said.text); }},
             {"byUs", [](const auto& said) { return said.byUs; }},
             {"arrived", [](const auto& said) { return said.arrived; }}},
            [](const auto& one, const auto& other) {
              return one.id == other.id && one.byUs == other.byUs;
            }},
      files_{{{"file", [](const auto& file) { return static_cast<int>(file.id); }},
              {"name", [](const auto& file) { return QString::fromStdString(file.name); }},
              {"sending", [](const auto& file) { return file.sending; }},
              {"status", [](const auto& file) { return QVariant::fromValue(toState(file.state)); }},
              {"part",
               [](const auto& file) {
                 return file.size == 0
                            ? 1.0
                            : static_cast<double>(file.moved) / static_cast<double>(file.size);
               }}},
             [](const auto& one, const auto& other) {
               return one.id == other.id && one.sending == other.sending;
             }} {}

void Device::set(const app::Computer& computer, const app::Settings& settings) {
  const auto* const known = settings.find(key_);
  const auto nextKnown = known == nullptr ? app::Known{} : *known;
  const auto nextStream = settings.streamOf(key_);
  if (computer == computer_ && nextKnown == known_ && nextStream == stream_) {
    return;
  }
  computer_ = computer;
  known_ = nextKnown;
  stream_ = nextStream;
  talk_.set(computer_.said);
  files_.set(computer_.files);
  holdsMouse_ = holdsMouse_ && canHoldMouse();
  emit changed();
}

QString Device::id() const {
  return QString::fromLatin1(
      QByteArray{reinterpret_cast<const char*>(key_.data()), static_cast<qsizetype>(key_.size())}
          .toHex());
}

QString Device::connection() const {
  if (!isOnline()) {
    return tr("Offline");
  }
  const auto running = static_cast<int>(computer_.commands.size());
  return (running > 0 ? tr("Runs commands here (%1) · ").arg(running) : QString{}) +
         tr("%1 · %2 ms")
             .arg(computer_.path == app::Path::relay       ? tr("Relay")
                  : computer_.path == app::Path::tailscale ? tr("Tailscale")
                  : computer_.path == app::Path::direct    ? tr("Direct")
                                                           : tr("LAN"))
             .arg(std::lround(milliseconds(computer_.roundTrip)));
}

QString Device::localAddress() const {
  // Computers find the IPv6 ones by themselves, and nobody can read them.
  const auto found = std::ranges::find_if(known_.addresses, [](const auto& address) {
    const auto host = net::split(address).host;
    return !net::isInTailnet(host) && host.find(':') == std::string::npos;
  });
  return found == known_.addresses.end() ? QString{} : QString::fromStdString(*found);
}

QStringList Device::tailnetAddresses() const {
  QStringList result;
  for (const auto& address : known_.addresses) {
    if (net::isInTailnet(net::split(address).host)) {
      result.append(QString::fromStdString(address));
    }
  }
  return result;
}

Device::Pairing Device::pairing() const {
  switch (computer_.stage) {
  case app::Stage::calling:
    return Pairing::Calling;
  case app::Stage::typeCode:
    return Pairing::TypeCode;
  case app::Stage::showCode:
    return Pairing::ShowCode;
  case app::Stage::waiting:
    return Pairing::Waiting;
  case app::Stage::away:
  case app::Stage::connected:
    return Pairing::None;
  }
  return Pairing::None;
}

Device::State Device::state() const {
  if (!computer_.use) {
    return State::Unused;
  }
  if (!isOnline()) {
    return State::Connecting;
  }
  if (computer_.ours != Access::allowed) {
    return State::Asking;
  }
  if (computer_.use->paused) {
    return State::Paused;
  }
  if (computer_.paused.byThem) {
    return State::HeldBack;
  }
  if (!computer_.use->show) {
    return State::Stopped;
  }
  return computer_.video.size == video::Size{} ? State::Starting : State::Shown;
}

QStringList Device::screens() const {
  QStringList result;
  for (const auto& screen : computer_.screens) {
    result.append(QString::fromStdString(screen.name));
  }
  return result;
}

int Device::screen() const {
  const auto found = std::ranges::find(computer_.screens, computer_.watched, &video::Screen::id);
  return found == computer_.screens.end() ? -1
                                          : static_cast<int>(found - computer_.screens.begin());
}

QString Device::whyDark() const {
  switch (computer_.dark) {
  case session::Dark::no:
    return {};
  case session::Dark::notAllowed:
    return tr("%1 does not show its screen yet. Someone there has to answer the question of kapc. "
              "On a "
              "Mac, kapc also needs Screen Recording in System Settings.")
        .arg(name());
  case session::Dark::failed:
    return tr("The screen of %1 cannot be seen now. It may be asleep. Trying again…").arg(name());
  }
  return {};
}

QString Device::trouble() const {
  const auto& [what, amount, slowWifiHere, slowWifiThere] = computer_.trouble;
  const bool isSlow = what == app::Trouble::What::narrow || what == app::Trouble::What::late;
  if (isSlow && slowWifiHere) {
    return slowWifiThere ? tr("Slow: both are on 2.4 GHz Wi-Fi, try 5 GHz")
                         : tr("Slow: you are on 2.4 GHz Wi-Fi, try 5 GHz");
  }
  if (isSlow && slowWifiThere) {
    return tr("Slow: 2.4 GHz Wi-Fi on %1").arg(name());
  }
  switch (what) {
  case app::Trouble::What::none:
    return {};
  case app::Trouble::What::silent:
    return tr("Waiting for %1…").arg(name());
  case app::Trouble::What::narrow:
    return tr("Less sharp, because only %1 Mbit/s get through").arg(amount / 1000.0, 0, 'f', 1);
  case app::Trouble::What::late:
    return tr("Delayed by %1 ms").arg(amount);
  }
  return {};
}

QVariantMap Device::statistics() const {
  const auto& video = computer_.video;
  return {{QStringLiteral("width"), video.size.width},
          {QStringLiteral("height"), video.size.height},
          {QStringLiteral("pictures"), video.pictures},
          {QStringLiteral("megabits"), static_cast<double>(video.bytes) * 8 / 1e6},
          {QStringLiteral("roundTrip"), milliseconds(computer_.roundTrip)},
          {QStringLiteral("delay"), milliseconds(video.delay)},
          {QStringLiteral("decoding"), milliseconds(video.decoding)},
          {QStringLiteral("inHardware"), video.inHardware}};
}

// ---- asking the node ----

void Device::change(std::function<void(app::Use&)> change) {
  tell_([key = key_, change = std::move(change)](app::Node& node) { node.changeUse(key, change); });
}

void Device::changeKnown(std::function<void(app::Known&)> change) {
  tell_([key = key_, change = std::move(change)](app::Node& node) {
    node.changeSettings([&](app::Settings& settings) {
      if (auto* const known = settings.find(key)) {
        change(*known);
      }
    });
  });
}

void Device::setName(const QString& name) {
  if (const auto text = name.trimmed().toStdString(); !text.empty()) {
    changeKnown([text](app::Known& known) { known.name = text; });
  }
}
void Device::setPaused(const bool on) {
  change([on](app::Use& use) { use.paused = on; });
}
void Device::setControls(const bool on) {
  change([on](app::Use& use) { use.control = on; });
}
void Device::setClipboard(const bool on) {
  change([on](app::Use& use) { use.clipboard = on; });
}
void Device::setListens(const bool on) {
  change([on](app::Use& use) { use.listen = on; });
}
void Device::setSpeaks(const bool on) {
  change([on](app::Use& use) { use.speak = on; });
}
void Device::setScreen(const int index) {
  if (index >= 0 && static_cast<std::size_t>(index) < computer_.screens.size()) {
    change([id = computer_.screens[static_cast<std::size_t>(index)].id](app::Use& use) {
      use.screen = id;
    });
  }
}
void Device::goHome() {
  constexpr input::Key kH = 0x7000B;
  pressWithCommand(kH);
}
void Device::showApps() {
  constexpr input::Key kTab = 0x7002B;
  pressWithCommand(kTab);
}
// The same as on the keyboard, so older versions understand it.
void Device::pressWithCommand(const input::Key key) {
  constexpr input::Key kCommand = 0x700E3;
  control([key](session::Controller& controller, net::Link& link) {
    controller.key(kCommand, true, link);
    controller.key(key, true, link);
    controller.key(key, false, link);
    controller.key(kCommand, false, link);
  });
}
QString Device::iconName() const {
  switch (kind()) {
  case Kind::Computer:
    break;
  case Kind::Phone:
  case Kind::Remote:
    return QStringLiteral("smartphone");
  case Kind::Agent:
    return QStringLiteral("agent");
  }
  return QStringLiteral("laptop");
}
void Device::nextScreen() {
  if (!computer_.screens.empty()) {
    setScreen((screen() + 1) % static_cast<int>(computer_.screens.size()));
  }
}
void Device::setHeldBack(const bool on) {
  tell_([key = key_, on](app::Node& node) { node.pauseForThem(key, on); });
}
void Device::setWithoutAsking(const bool on) {
  changeKnown([on](app::Known& known) { known.withoutAsking = on; });
}
void Device::setMaySeeScreen(const bool on) {
  changeKnown([on](app::Known& known) { known.may.screen = on; });
}
void Device::setMayUseMouse(const bool on) {
  changeKnown([on](app::Known& known) { known.may.mouse = on; });
}
void Device::setMayUseKeys(const bool on) {
  changeKnown([on](app::Known& known) { known.may.keys = on; });
}
void Device::setMayUseClipboard(const bool on) {
  changeKnown([on](app::Known& known) { known.may.clipboard = on; });
}
void Device::setMayShare(const bool on) {
  changeKnown([on](app::Known& known) { known.may.share = on; });
}
void Device::setMayRunCommands(const bool on) {
  changeKnown([on](app::Known& known) { known.may.shell = on; });
}
void Device::removePort(const int port) {
  changeKnown([port](app::Known& known) { std::erase(known.ports, port); });
}
void Device::setStaysAwake(const bool on) {
  tell_([key = key_, on](app::Node& node) { node.keepAwake(key, on); });
}
void Device::setQuality(const int quality) {
  changeKnown([quality](app::Known& known) { known.quality = orNothing<app::Quality>(quality); });
}
void Device::setPerSecond(const int perSecond) {
  changeKnown([perSecond](app::Known& known) { known.perSecond = orNothing<int>(perSecond); });
}
void Device::setLeastPerSecond(const int least) {
  changeKnown([least](app::Known& known) { known.leastPerSecond = orNothing<int>(least); });
}

Device::Controller Device::controller() const {
  return [tell = tell_, key = key_](app::Node::Control use) {
    tell([key, use = std::move(use)](app::Node& node) { node.control(key, use); });
  };
}

void Device::use() {
  tell_([key = key_](app::Node& node) { node.use(key); });
}
void Device::start() {
  change([](app::Use& use) { use.show = true; });
}
void Device::stop() {
  change([](app::Use& use) { use.show = false; });
}
void Device::end() {
  tell_([key = key_, isUsed = computer_.use.has_value()](app::Node& node) {
    isUsed ? node.stopUsing(key) : node.answer(key, false);
  });
}
void Device::setCall(const bool isIn, const bool isRung) {
  if (isIn != isInCall_ || isRung != isRung_) {
    isInCall_ = isIn;
    isRung_ = isRung;
    emit changed();
  }
}
bool Device::canHoldMouse() const {
  // Older computers do not know how, and do not say where their pointer is either.
  return input::MouseHold::isPossible() && computer_.pointerAt.has_value() && computer_.use &&
         computer_.use->control && mayControl() && hasMouse() && state() == State::Shown;
}
void Device::setDriven(const bool on) {
  if (std::exchange(isDriven_, on) != on) {
    emit changed();
  }
}
void Device::drive(const bool on) {
  setHoldsMouse(false);
  if (on) {
    emit driveAsked();
  }
  if (on != controls()) {
    setControls(on);
  }
}
void Device::setHoldsMouse(const bool on) {
  if (const bool next = on && canHoldMouse(); next != holdsMouse_) {
    holdsMouse_ = next;
    emit changed();
  }
}
void Device::setQuestion(const Question question) {
  if (std::exchange(question_, question) != question) {
    emit changed();
  }
}
void Device::stopShowing() {
  tell_([key = key_](app::Node& node) { node.stopShowing(key); });
}
QString Device::workingApp() const {
  return computer_.working ? QString::fromStdString(computer_.working->app) : QString{};
}
int Device::workingWindow() const {
  return computer_.working ? static_cast<int>(computer_.working->window) : 0;
}
QPoint Device::workingAt() const {
  if (!computer_.working) {
    return {};
  }
  const auto& [left, top, width, height] = computer_.working->at;
  return {left + width / 2, top + height / 2};
}
QString Device::whoWorks() const {
  return computer_.about ? QString::fromStdString(computer_.about->working) : QString{};
}
bool Device::whoWaits() const {
  return computer_.about && computer_.about->waits;
}
void Device::yield(const bool on) {
  tell_([key = key_, on](app::Node& node) { node.yield(key, on); });
}
void Device::takeOver(const bool on) {
  tell_([key = key_, on](app::Node& node) { node.takeOver(key, on); });
}
void Device::setKeepsInput(const bool on) {
  tell_([key = key_, on](app::Node& node) { node.keepInput(key, on); });
}

void Device::enter(const QString& code) {
  tell_([key = key_, code = code.toStdString()](app::Node& node) { node.enter(key, code); });
}
void Device::approve() {
  tell_([key = key_](app::Node& node) { node.approve(key); });
}
void Device::cancelPairing() {
  tell_([key = key_](app::Node& node) { node.cancel(key); });
}

void Device::refresh() {
  tell_([key = key_](app::Node& node) { node.refresh(key); });
}
void Device::forget() {
  tell_([key = key_](app::Node& node) { node.forget(key); });
}
void Device::addAddress(const QString& address) {
  if (const auto text = address.trimmed().toStdString(); !text.empty()) {
    changeKnown([text](app::Known& known) {
      std::erase(known.addresses, text);
      known.addresses.insert(known.addresses.begin(), text);
    });
    refresh();
  }
}
void Device::setRoute(const Route route) {
  changeKnown([route](app::Known& known) { known.route = static_cast<app::Route>(route); });
  refresh();
}

void Device::say(const QString& text) {
  if (const auto trimmed = text.trimmed().toStdString(); !trimmed.empty()) {
    tell_([key = key_, trimmed](app::Node& node) { node.say(key, trimmed); });
  }
}
void Device::clearTalk() {
  tell_([key = key_](app::Node& node) { node.clearTalk(key); });
}
void Device::send(const QUrl& file) {
  tell_([key = key_, path = toPath(file)](app::Node& node) { node.offerFile(key, path); });
}
void Device::save(const int id, const QUrl& to) {
  tell_([key = key_, id = static_cast<std::uint32_t>(id), path = toPath(to)](app::Node& node) {
    node.acceptFile(key, id, path);
  });
}
void Device::stopFile(const int id, const bool sending) {
  tell_([key = key_, id = static_cast<std::uint32_t>(id), sending](app::Node& node) {
    node.stopFile(key, id, sending);
  });
}

} // namespace view
