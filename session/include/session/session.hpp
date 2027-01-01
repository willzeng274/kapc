#pragma once

#include <desktop/status.hpp>
#include <net/address.hpp>
#include <session/chat.hpp>
#include <session/clipboard_share.hpp>
#include <session/control_host.hpp>
#include <session/controller.hpp>
#include <session/courtesy.hpp>
#include <session/elements_guest.hpp>
#include <session/elements_host.hpp>
#include <session/invitation.hpp>
#include <session/pointer_share.hpp>
#include <session/rights.hpp>
#include <session/screen_host.hpp>
#include <session/screen_viewer.hpp>
#include <session/sound_share.hpp>

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace session {

enum class Allows : std::uint8_t {
  no = 1, // The person there is asked when it is wanted.
  yes,
  notTheSystem, // The person did, but the system does not yet.
};
// Where a computer can be met when there is no other way to it.
struct MeetingPlace {
  std::string address{}; // At the relay. Empty if it does not wait there.
  std::string relay{};   // Its URL, or empty for the usual one.
  bool operator==(const MeetingPlace&) const = default;
};
// How a computer is, and what the other one may do there.
struct About {
  desktop::Status status{};
  Allows screen{Allows::no};
  Allows input{Allows::no};
  Allows clipboard{Allows::no};
  Allows share{Allows::no};
  Allows shell{Allows::no};
  bool isClosed{};
  std::string working{}; // The program that uses it now, and in which app. Empty if none does.
  bool waits{};          // That one, for a person who has what it was using.
  bool isOnSlowWifi{};   // 2.4 GHz, where 5 GHz would mostly be faster.
  MeetingPlace meeting{};
  bool operator==(const About&) const = default;
};

// Of a third computer, by one that shares this one with it.
struct Introduction {
  Invitation invitation{}; // Made by the third one.
  May may{};
  std::chrono::system_clock::time_point until{}; // Zero if it does not end.
};

// Everything that goes on between this computer and another one that it is
// connected to and trusts.
class Session {
public:
  struct Parts {
    // Called on other threads. wake means that it is time for update.
    std::function<void()> wake;
    std::function<void(video::Picture)> onPicture;
    ScreenHost::Take take = ScreenHost::takeFromScreen;
    ControlHost::Make makeInjector = input::Injector::make;
    PointerHost::Look look = desktop::currentPointer;
    PointerHost::Where whereIsPointer = desktop::pointerPlace;
    SoundShare::Devices devices = SoundShare::realDevices();
    ElementsHost::Make makeReader = elements::Reader::make;
    ElementsHost::MakeHands makeHands = behind::Hands::make;
    Courtesy::Look lookForPerson = desktop::lastInput;
  };
  explicit Session(const Parts& parts);

  // ---- using the other computer ----

  void askToUse(net::Link& link);
  void stopUsing(net::Link& link);
  [[nodiscard]] Access ours() const { return ours_; }
  ScreenViewer& viewer() { return viewer_; }
  Controller& controller() { return controller_; }
  PointerGuest& pointer() { return pointerThere_; }
  ElementsGuest& elements() { return elementsThere_; }
  // What came since the last call.
  [[nodiscard]] std::vector<ElementsGuest::Answer> answers() { return std::exchange(answers_, {}); }
  void pause(bool on, net::Link& link);
  [[nodiscard]] const Pause& paused() const { return paused_; }
  // Whether the other computer ended this since the last call.
  [[nodiscard]] bool stoppedShowing() { return std::exchange(stoppedShowing_, false); }
  [[nodiscard]] bool tookBack() { return std::exchange(tookBack_, false); }

  // Says that whoever uses the other computer is a program, which lets people go first.
  void sayProgram(net::Link& link);
  // False while a person there has what we were using.
  [[nodiscard]] bool isOurTurn() const { return isOurTurn_; }
  // The person told us to.
  void goOn(net::Link& link);
  // For all programs that use the other computer.
  void takeOver(bool on, net::Link& link);

  // ---- being used by it ----

  [[nodiscard]] bool isProgram() const { return isProgram_; }
  // What that program does here. Nothing once it did nothing for a while.
  [[nodiscard]] std::optional<ElementsHost::Working> working(net::Time now) const;
  [[nodiscard]] bool isYielding() const { return courtesy_.isYielding(); }
  // Takes over from that program, or gives it back.
  void yield(bool on, net::Time now);
  // Whether the other computer wants that for all programs, since the last call.
  [[nodiscard]] std::optional<bool> wantsTurn() { return std::exchange(wantsTurn_, {}); }

  // asked until someone answers it.
  [[nodiscard]] Access theirs() const { return standing_.access; }
  void answer(bool allowed, net::Link& link);
  // Holds at once.
  void setMay(const May& may, net::Link& link);
  // Whether it waits for something that it may not do.
  [[nodiscard]] bool wantsScreen() const { return !standing_.may.screen && host_.isWatched(); }
  [[nodiscard]] bool wantsInput() const { return !standing_.may.anyInput() && control_.isWanted(); }
  // At first, and whenever they change.
  void setScreens(std::vector<video::Screen> screens, net::Link& link);
  [[nodiscard]] bool isControlled() const { return control_.isControlled(); }
  // Where they moved the mouse last, and when.
  [[nodiscard]] const ControlHost& control() const { return control_; }
  // Someone else who uses this computer moved the mouse there last.
  void tellOther(std::string name, const std::optional<PointerHost::Place>& place) {
    other_ = std::move(name);
    otherPlace_ = place;
  }
  [[nodiscard]] ControlHost::Lately usedLately() { return control_.lately(); }
  [[nodiscard]] bool isWatched() const { return standing_.may.screen && host_.isWatched(); }
  void pauseForThem(bool on, net::Link& link);
  [[nodiscard]] const Pause& pausedForThem() const { return standing_.pause; }
  // They stay allowed to start again.
  void stopShowing(net::Link& link);
  // Keeps the mouse and the keyboard for whoever sits here, until it is off again. Then the other
  // computer goes on, if it still wants to.
  void keepInput(bool on, net::Link& link);
  [[nodiscard]] bool keepsInput() const { return standing_.keepsInput; }

  // ---- how they are ----

  // Only sends what is new.
  void tellAbout(const About& about, net::Link& link);
  // Nothing until the other computer told.
  [[nodiscard]] const std::optional<About>& about() const { return about_; }

  // ---- finding a direct way ----

  void tellReach(const std::vector<net::Address>& addresses, net::Link& link);
  // What the other computer told since the last call.
  [[nodiscard]] std::optional<std::vector<net::Address>> reach() {
    return std::exchange(reach_, {});
  }

  // ---- sharing them ----

  void introduce(const Introduction& introduction, net::Link& link);
  // A phone that is connected to this computer.
  struct Brought {
    Invitation invitation{};
    std::uint16_t port{};
  };
  static void bring(const Brought& phone, net::Link& link);
  // One that is connected to the other computer.
  [[nodiscard]] std::optional<Brought> takeBrought() { return std::exchange(brought_, {}); }
  // Whether the other computer wants to share this one, and may not.
  [[nodiscard]] bool wantsShare() const { return !standing_.may.share && introduction_; }
  // Whom it brought, once it may do that.
  [[nodiscard]] std::optional<Introduction> takeIntroduction() {
    return standing_.may.share ? std::exchange(introduction_, {}) : std::nullopt;
  }
  void refuseIntroduction() { introduction_.reset(); }

  // ---- staying awake to be reached later ----

  void askToStayAwake(bool on, net::Link& link);
  // What the other computer wants since the last call. Answer with tellAwake.
  [[nodiscard]] std::optional<bool> wantsUsAwake() { return std::exchange(wantsUsAwake_, {}); }
  void tellAwake(bool on, net::Link& link);
  // Whether the other one does. Nothing until it told.
  [[nodiscard]] std::optional<bool> staysAwake() const { return staysAwake_; }

  // ---- both ----

  SoundShare& sound() { return sound_; }
  [[nodiscard]] bool isSharing() const {
    return (ours_ == Access::allowed && !paused_.isOn()) ||
           (standing_.access == Access::allowed && !standing_.pause.isOn());
  }
  // Only while one of them uses the other, and not if this computer keeps its own from the one that
  // uses it.
  [[nodiscard]] bool sharesClipboard() const {
    return (ours_ == Access::allowed && !paused_.isOn()) || rights_.clipboard == Right::yes;
  }
  // What was copied there, once.
  [[nodiscard]] std::optional<clipboard::Content> copied() { return clipboard_.take(); }

  void on(const net::Event& event, net::Link& link, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  bool onGeneral(net::ByteView message, net::Link& link);
  // What only counts from a computer that may use this one.
  bool onUse(net::ByteView message, net::Link& link, net::Time now);
  void tellScreens(net::Link& link);
  void stopForThem();
  void showControl();
  // After every change of standing_, and the only place that tells the parts.
  void apply(net::Link& link);

  Access ours_{};
  Standing standing_; // Of the other computer here.
  Rights rights_;
  std::optional<About> about_;
  std::optional<About> told_;
  std::optional<Introduction> introduction_;
  std::optional<Brought> brought_;
  std::optional<std::vector<net::Address>> reach_;
  Pause paused_;
  std::optional<bool> wantsUsAwake_;
  std::optional<bool> staysAwake_;
  bool stoppedShowing_{};
  bool tookBack_{};
  std::vector<video::Screen> screens_;

  ScreenHost host_;
  ScreenViewer viewer_;
  ControlHost control_;
  Controller controller_;
  PointerHost pointerHere_;
  PointerGuest pointerThere_;
  std::string other_;
  std::optional<PointerHost::Place> otherPlace_;
  ClipboardShare clipboard_;
  SoundShare sound_;
  ElementsHost elementsHere_;
  ElementsGuest elementsThere_;
  std::vector<ElementsGuest::Answer> answers_;

  bool isProgram_{};
  Courtesy courtesy_;
  bool toldTurn_{true};
  bool isOurTurn_{true};
  std::optional<bool> wantsTurn_;
};

} // namespace session
