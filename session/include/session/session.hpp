#pragma once

#include <session/clipboard_share.hpp>
#include <session/control_host.hpp>
#include <session/controller.hpp>
#include <session/file_share.hpp>
#include <session/screen_host.hpp>
#include <session/screen_viewer.hpp>
#include <session/sound_share.hpp>

#include <functional>
#include <string>
#include <vector>

namespace session {

struct Said {
  bool byUs{};
  std::string text;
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
    std::vector<Said> said{}; // In a connection before this one.
  };
  explicit Session(const Parts& parts);

  // ---- using the other computer ----

  void askToUse(net::Link& link);
  void stopUsing(net::Link& link);
  [[nodiscard]] Access ours() const { return ours_; }
  ScreenViewer& viewer() { return viewer_; }
  Controller& controller() { return controller_; }

  // ---- being used by it ----

  // asked until someone answers it.
  [[nodiscard]] Access theirs() const { return theirs_; }
  void answer(bool allowed, net::Link& link);
  // At first, and whenever they change.
  void setScreens(std::vector<video::Screen> screens, net::Link& link);
  [[nodiscard]] bool isControlled() const { return control_.isControlled(); }

  // ---- both ----

  void say(const std::string& text, net::Link& link);
  [[nodiscard]] const std::vector<Said>& said() const { return said_; }
  FileShare& files() { return files_; }
  SoundShare& sound() { return sound_; }
  // One of them uses the other. Only then they have one clipboard.
  [[nodiscard]] bool isSharing() const {
    return ours_ == Access::allowed || theirs_ == Access::allowed;
  }
  // What was copied there, once.
  [[nodiscard]] std::optional<clipboard::Content> copied() { return clipboard_.take(); }

  void on(const net::Event& event, net::Link& link, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  bool onGeneral(net::ByteView message);
  void tellScreens(net::Link& link);
  void stopForThem();

  Access ours_{};
  Access theirs_{};
  std::vector<video::Screen> screens_;
  std::vector<Said> said_;

  ScreenHost host_;
  ScreenViewer viewer_;
  ControlHost control_;
  Controller controller_;
  ClipboardShare clipboard_;
  FileShare files_;
  SoundShare sound_;
};

} // namespace session
