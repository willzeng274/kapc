#pragma once

#include <session/chat.hpp>
#include <session/clipboard_share.hpp>
#include <session/control_host.hpp>
#include <session/controller.hpp>
#include <session/screen_host.hpp>
#include <session/screen_viewer.hpp>
#include <session/sound_share.hpp>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace session {

// Of what one computer sees and does of the other. Nothing goes on while either
// wants that.
struct Pause {
  bool byUs{};
  bool byThem{};
  [[nodiscard]] bool isOn() const { return byUs || byThem; }
  bool operator==(const Pause&) const = default;
};

enum class Access : std::uint8_t { none, asked, allowed, refused };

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
    ControlHost::Look look = desktop::currentPointer;
    SoundShare::Devices devices = SoundShare::realDevices();
  };
  explicit Session(const Parts& parts);

  // ---- using the other computer ----

  void askToUse(net::Link& link);
  void stopUsing(net::Link& link);
  [[nodiscard]] Access ours() const { return ours_; }
  ScreenViewer& viewer() { return viewer_; }
  Controller& controller() { return controller_; }
  void pause(bool on, net::Link& link);
  [[nodiscard]] const Pause& paused() const { return paused_; }
  // Whether the other computer ended this since the last call.
  [[nodiscard]] bool stoppedShowing() { return std::exchange(stoppedShowing_, false); }
  [[nodiscard]] bool tookBack() { return std::exchange(tookBack_, false); }

  // ---- being used by it ----

  // asked until someone answers it.
  [[nodiscard]] Access theirs() const { return theirs_; }
  void answer(bool allowed, net::Link& link);
  // At first, and whenever they change.
  void setScreens(std::vector<video::Screen> screens, net::Link& link);
  [[nodiscard]] bool isControlled() const { return control_.isControlled(); }
  [[nodiscard]] bool isWatched() const { return host_.isWatched(); }
  void pauseForThem(bool on, net::Link& link);
  [[nodiscard]] const Pause& pausedForThem() const { return pausedForThem_; }
  // They stay allowed to start again.
  void stopShowing(net::Link& link);
  void takeBack(net::Link& link);

  // ---- staying awake to be reached later ----

  void askToStayAwake(bool on, net::Link& link);
  // What the other computer wants since the last call. Answer with tellAwake.
  [[nodiscard]] std::optional<bool> wantsUsAwake() { return std::exchange(wantsUsAwake_, {}); }
  void tellAwake(bool on, net::Link& link);
  // Whether the other one does. Nothing until it told.
  [[nodiscard]] std::optional<bool> staysAwake() const { return staysAwake_; }

  // ---- both ----

  SoundShare& sound() { return sound_; }
  // One of them uses the other. Only then they have one clipboard.
  [[nodiscard]] bool isSharing() const {
    return (ours_ == Access::allowed && !paused_.isOn()) ||
           (theirs_ == Access::allowed && !pausedForThem_.isOn());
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
  void applyPause(net::Link& link);

  Access ours_{};
  Access theirs_{};
  Pause paused_;
  Pause pausedForThem_;
  std::optional<bool> wantsUsAwake_;
  std::optional<bool> staysAwake_;
  bool stoppedShowing_{};
  bool tookBack_{};
  std::vector<video::Screen> screens_;

  ScreenHost host_;
  ScreenViewer viewer_;
  ControlHost control_;
  Controller controller_;
  ClipboardShare clipboard_;
  SoundShare sound_;
};

} // namespace session
