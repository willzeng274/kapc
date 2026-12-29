#pragma once

#include <net/link.hpp>
#include <video/screen.hpp>
#include <video/sender.hpp>

#include <functional>
#include <memory>
#include <optional>

namespace session {

// Shows a screen of this computer to one that asks for it.
class ScreenHost {
public:
  // Starts to take pictures, until what it returns is gone.
  struct Wanted {
    std::uint32_t screen{};
    bool withPointer{};
    int perSecond{};
  };
  struct Pictures {
    virtual ~Pictures() = default;
    // False if they have to be taken from the start for that.
    virtual bool showPointer(bool) { return false; }
  };
  using Take = std::function<std::shared_ptr<Pictures>(const Wanted& wanted,
                                                       video::Capture::OnPicture onPicture)>;
  static std::shared_ptr<Pictures> takeFromScreen(const Wanted& wanted,
                                                  video::Capture::OnPicture onPicture);

  // wake is called on another thread when it is time for update.
  ScreenHost(std::function<void()> wake, Take take = takeFromScreen);
  ~ScreenHost();

  // Call it once connected, and when the screens change.
  void tellScreens(const std::vector<video::Screen>& screens, net::Link& link);
  void stop();
  [[nodiscard]] bool isWatched() const { return watched_ != nullptr; }
  // Whoever watches hears if it may not.
  void allow(bool on);
  // Whoever watches keeps the last picture.
  void pause(bool on);
  // Whoever uses the mouse of this computer from another one sees the pointer
  // there without any delay, so the video does not need it.
  void showPointer(bool shows);
  // Which is when pictures should rather be fast than sharp.
  void hurry(bool on);
  // False if the message is about something else.
  bool on(net::ByteView message, net::Link& link, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Link& link, net::Time now);

private:
  struct Watched;
  // Returns when to call it again.
  net::Time tellSettled(net::Link& link, net::Time now);
  void tellRoom(double bytesPerSecond, net::Link& link, net::Time now);
  std::function<void()> wake_;
  Take take_;
  bool withPointer_{true};
  bool isAllowed_{true};
  bool isPaused_{};
  bool inHurry_{};
  std::unique_ptr<Watched> watched_;
};

} // namespace session
