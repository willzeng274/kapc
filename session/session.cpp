#include <session/session.hpp>

#include "send.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>

namespace session {

namespace {

constexpr int kNoBattery = 255; // Others are from 0 to 100.
// The year 5138, which every clock can count to.
constexpr std::uint64_t kLastEnd = 100'000'000'000;

} // namespace

Session::Session(const Parts& parts)
    : host_{parts.wake, parts.take}, viewer_{parts.wake, parts.onPicture},
      control_{parts.makeInjector}, pointerHere_{parts.look, parts.whereIsPointer},
      sound_{parts.wake, parts.devices},
      elementsHere_{parts.wake, parts.makeReader, parts.makeInjector, parts.makeHands},
      courtesy_{parts.lookForPerson} {
  elementsHere_.askFirst([this](const std::uint32_t window) {
    return !isProgram_ || courtesy_.mayUse(window, net::Clock::now());
  });
}

void Session::sayProgram(net::Link& link) {
  send(Program{}, net::Stream::control, link);
}

void Session::goOn(net::Link& link) {
  isOurTurn_ = true;
  send(GoOn{}, net::Stream::input, link);
}

void Session::takeOver(const bool on, net::Link& link) {
  send(TakeOver{.on = on}, net::Stream::control, link);
}

std::optional<ElementsHost::Working> Session::working(const net::Time now) const {
  if (!isProgram_ || !courtesy_.isWorking(now)) {
    return std::nullopt;
  }
  return courtesy_.window() == 0 ? ElementsHost::Working{} : elementsHere_.working();
}

void Session::yield(const bool on, const net::Time now) {
  if (on) {
    courtesy_.yield(now);
    control_.letGoOfKeys();
  } else {
    courtesy_.goOn(now);
  }
}

void Session::askToUse(net::Link& link) {
  ours_ = Access::asked;
  send(AskToUse{}, net::Stream::control, link);
}

void Session::pause(const bool on, net::Link& link) {
  paused_.byUs = on;
  send(PauseUse{.on = on, .watching = true}, net::Stream::control, link);
}

void Session::pauseForThem(const bool on, net::Link& link) {
  standing_.pause.byUs = on;
  apply(link);
  send(PauseUse{.on = on, .watching = false}, net::Stream::control, link);
}

void Session::apply(net::Link& link) {
  rights_ = rightsOf(standing_);
  const bool isPaused = standing_.pause.isOn();
  host_.allow(rights_.screen != Right::no);
  host_.pause(isPaused);
  control_.allow({.mouse = rights_.mouse != Right::no, .keys = rights_.keys != Right::no}, link);
  control_.pause(isPaused, link);
  sound_.allowSystem(rights_.screen == Right::yes);
  sound_.allowVoice(rights_.voice == Right::yes);
  elementsHere_.allow(rights_.look == Right::yes, rights_.act == Right::yes);
  showControl();
}

void Session::stopShowing(net::Link& link) {
  stopForThem();
  send(StopShowing{}, net::Stream::control, link);
}

void Session::keepInput(const bool on, net::Link& link) {
  standing_.keepsInput = on;
  apply(link);
}

void Session::stopUsing(net::Link& link) {
  ours_ = Access::none;
  paused_ = {};
  viewer_.stop(link);
  controller_.stop(link);
  sound_.listen(false, link);
  sound_.speak(false);
  send(StopUsing{}, net::Stream::control, link);
}

// Whoever uses the mouse needs speed, and does not want the pointer to be late.
void Session::showControl() {
  host_.showPointer(!control_.isControlled() && !pointerHere_.isDrawnThere());
  host_.hurry(control_.isControlled());
}

void Session::stopForThem() {
  host_.stop();
  control_.stop();
  pointerHere_.stop();
  showControl();
  sound_.stopForThem();
}

void Session::tellAbout(const About& about, net::Link& link) {
  if (told_ == about) {
    return;
  }
  told_ = about;
  constexpr std::size_t kLongest = 100; // A line on the other screen.
  const auto& status = about.status;
  send(Report{.system = status.system.substr(0, kLongest),
              .screen = static_cast<Reported>(about.screen),
              .input = static_cast<Reported>(about.input),
              .clipboard = static_cast<Reported>(about.clipboard),
              .closed = about.isClosed,
              .locked = status.isLocked,
              .battery = static_cast<std::uint8_t>(status.battery.value_or(kNoBattery)),
              .charging = status.isCharging,
              .share = static_cast<Reported>(about.share),
              .shell = static_cast<Reported>(about.shell),
              .working = about.working.substr(0, 2 * kLongest),
              .waits = about.waits,
              .slow_wifi = about.isOnSlowWifi,
              .meets_as = about.meeting.address,
              .meets_at = about.meeting.relay,
              .follows_swipes = status.followsSwipes,
              .phone = status.phone,
              .by_cable = status.byCable,
              .itself = status.isItself},
       net::Stream::control, link);
}

void Session::tellReach(const std::vector<net::Address>& addresses, net::Link& link) {
  std::string lines;
  for (const auto& address : addresses) {
    lines += net::toString(address) + "\n";
  }
  send(Reach{.addresses = lines}, net::Stream::control, link);
}

void Session::bring(const Brought& phone, net::Link& link) {
  send(Bring{.invitation = toText(phone.invitation), .port = phone.port}, net::Stream::control,
       link);
}

void Session::introduce(const Introduction& introduction, net::Link& link) {
  const auto until =
      std::chrono::duration_cast<std::chrono::seconds>(introduction.until.time_since_epoch());
  const auto& may = introduction.may;
  send(Introduce{.invitation = toText(introduction.invitation),
                 .screen = may.screen,
                 .input = may.allInput(),
                 .clipboard = may.clipboard,
                 .until = static_cast<std::uint64_t>(until.count()),
                 .shell = may.shell},
       net::Stream::control, link);
}

void Session::askToStayAwake(const bool on, net::Link& link) {
  send(KeepAwake{.on = on}, net::Stream::control, link);
}

void Session::tellAwake(const bool on, net::Link& link) {
  send(StaysAwake{.on = on}, net::Stream::control, link);
}

void Session::answer(const bool allowed, net::Link& link) {
  standing_.access = allowed ? Access::allowed : Access::refused;
  send(MayUse{.allowed = allowed}, net::Stream::control, link);
  allowed ? tellScreens(link) : stopForThem();
  apply(link);
}

void Session::setMay(const May& may, net::Link& link) {
  standing_.may = may;
  apply(link);
}

void Session::setScreens(std::vector<video::Screen> screens, net::Link& link) {
  screens_ = std::move(screens);
  control_.setScreens(screens_);
  pointerHere_.setScreens(screens_);
  if (standing_.access == Access::allowed) {
    tellScreens(link);
  }
}

void Session::tellScreens(net::Link& link) {
  host_.tellScreens(screens_, link);
}

bool Session::onGeneral(const net::ByteView message, net::Link& link) {
  if (kapb::decode<AskToUse>(message)) {
    standing_.access = Access::asked;
    apply(link);
    return true;
  }
  if (kapb::decode<StopUsing>(message)) {
    standing_.access = Access::none;
    standing_.pause = {};
    stopForThem();
    apply(link);
    return true;
  }
  if (const auto may = kapb::decode<MayUse>(message)) {
    ours_ = may->allowed ? Access::allowed : Access::refused;
    return true;
  }
  if (const auto pause = kapb::decode<PauseUse>(message)) {
    if (pause->watching) {
      standing_.pause.byThem = pause->on;
      apply(link);
    } else {
      paused_.byThem = pause->on;
    }
    return true;
  }
  if (const auto about = kapb::decode<Report>(message)) {
    about_ = {.status = {.system = std::string{about->system},
                         .isLocked = about->locked,
                         .battery = about->battery == kNoBattery
                                        ? std::nullopt
                                        : std::optional<int>{about->battery},
                         .isCharging = about->charging,
                         .followsSwipes = about->follows_swipes.value_or(false),
                         .phone = std::string{about->phone.value_or("")},
                         .byCable = about->by_cable.value_or(false),
                         .isItself = about->itself.value_or(false)},
              .screen = static_cast<Allows>(about->screen),
              .input = static_cast<Allows>(about->input),
              .clipboard = static_cast<Allows>(about->clipboard),
              .share = static_cast<Allows>(about->share.value_or(Reported::no)),
              .shell = static_cast<Allows>(about->shell.value_or(Reported::no)),
              .isClosed = about->closed,
              .working = std::string{about->working.value_or("")},
              .waits = about->waits.value_or(false),
              .isOnSlowWifi = about->slow_wifi.value_or(false),
              .meeting = {.address = std::string{about->meets_as.value_or("")},
                          .relay = std::string{about->meets_at.value_or("")}}};
    return true;
  }
  if (const auto told = kapb::decode<Reach>(message)) {
    reach_.emplace();
    for (std::string_view rest = told->addresses; !rest.empty();) {
      const auto end = std::min(rest.find('\n'), rest.size());
      const auto address = net::toAddress(std::string{rest.substr(0, end)});
      if (address && net::isUsable(*address)) {
        reach_->push_back(*address);
      }
      rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return true;
  }
  if (const auto introduce = kapb::decode<Introduce>(message)) {
    if (auto invitation = toInvitation(introduce->invitation)) {
      introduction_ = {.invitation = std::move(*invitation),
                       .may = {.screen = introduce->screen,
                               .mouse = introduce->input,
                               .keys = introduce->input,
                               .clipboard = introduce->clipboard,
                               .shell = introduce->shell.value_or(false)},
                       .until = std::chrono::system_clock::time_point{
                           std::chrono::seconds{std::min(introduce->until, kLastEnd)}}};
    }
    return true;
  }
  if (const auto bring = kapb::decode<Bring>(message)) {
    if (auto invitation = toInvitation(bring->invitation)) {
      brought_ = {.invitation = std::move(*invitation), .port = bring->port};
    }
    return true;
  }
  if (const auto keep = kapb::decode<KeepAwake>(message)) {
    wantsUsAwake_ = keep->on;
    return true;
  }
  if (const auto stays = kapb::decode<StaysAwake>(message)) {
    staysAwake_ = stays->on;
    return true;
  }
  if (kapb::decode<Program>(message)) {
    isProgram_ = true;
    return true;
  }
  if (const auto turn = kapb::decode<Turn>(message)) {
    isOurTurn_ = turn->yours;
    return true;
  }
  if (const auto over = kapb::decode<TakeOver>(message)) {
    if (rights_.mouse != Right::no || rights_.keys != Right::no) {
      wantsTurn_ = over->on;
    }
    return true;
  }
  if (kapb::decode<StopShowing>(message)) {
    stoppedShowing_ = true;
    return true;
  }
  if (kapb::decode<TakeBack>(message)) {
    tookBack_ = true;
    return true;
  }
  return false;
}

bool Session::onUse(const net::ByteView message, net::Link& link, const net::Time now) {
  if (standing_.access != Access::allowed) {
    return false;
  }
  if (isProgram_ && kapb::decode<GoOn>(message)) {
    courtesy_.goOn(now);
    return true;
  }
  if (isProgram_ && ControlHost::isUse(message) && !courtesy_.mayUse(std::nullopt, now)) {
    return true;
  }
  if (kapb::decode<Watch>(message)) {
    pointerHere_.look(message);
    showControl(); // Before the first picture.
  }
  if (kapb::decode<TakeControl>(message)) {
    pointerHere_.startAgain();
  }
  if (control_.on(message, link, now)) {
    showControl();
    return true;
  }
  return host_.on(message, link, now) || sound_.on(message) || elementsHere_.on(message, link);
}

void Session::on(const net::Event& event, net::Link& link, const net::Time now) {
  if (const auto* const datagram = std::get_if<net::DatagramReceived>(&event)) {
    return sound_.onDatagram(datagram->data);
  }
  const auto& [stream, message] = std::get<net::MessageReceived>(event);
  if (auto answer = ElementsGuest::on(message)) {
    answers_.push_back(std::move(*answer));
    return;
  }
  if (onUse(message, link, now) || onGeneral(message, link) || controller_.on(message, link) ||
      pointerThere_.on(message) || viewer_.on(stream, message, now)) {
    return;
  }
  if (clipboard_.on(message) && !sharesClipboard()) {
    clipboard_ = {};
  }
}

net::Time Session::update(net::Link& link, const net::Time now) {
  viewer_.update(link);
  controller_.update(link);
  sound_.update(link);
  elementsHere_.update(link);
  const bool wasControlled = control_.isControlled();
  auto next = control_.update(link, now);
  if (isProgram_) {
    courtesy_.used(std::max(control_.usedAt(), elementsHere_.typedAt()));
    next = std::min(next, courtesy_.update(now));
    if (const bool isTurn = !courtesy_.isYielding(); isTurn != toldTurn_) {
      toldTurn_ = isTurn;
      send(Turn{.yours = isTurn}, net::Stream::input, link);
      if (!isTurn) {
        control_.letGoOfKeys();
      }
    }
  }
  if (control_.isControlled() != wasControlled) {
    showControl();
  }
  next = std::min(
      next, pointerHere_.update({.isWatched = host_.isWatched() && rights_.screen == Right::yes,
                                 .isControlled = control_.isControlled(),
                                 .theirs = control_.place(),
                                 .movedAt = control_.movedAt(),
                                 .moves = control_.moves(),
                                 .others = otherPlace_,
                                 .who = other_},
                                link, now));
  return std::min(host_.update(link, now), next);
}

} // namespace session
