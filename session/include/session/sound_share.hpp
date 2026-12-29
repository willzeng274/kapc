#pragma once

#include <net/link.hpp>
#include <sound/devices.hpp>
#include <sound/stream.hpp>

#include <functional>
#include <memory>

namespace session {

// Sends what this computer plays and hears, and plays what comes from the other.
class SoundShare {
public:
  struct Devices {
    std::function<sound::Device(sound::OnSamples)> system;
    std::function<sound::Device(sound::OnSamples)> microphone;
    std::function<sound::Device(sound::Fill)> speaker;
    // For the microphone of the other computer.
    std::function<sound::Device(sound::Fill)> voice;
  };
  [[nodiscard]] static Devices realDevices();

  // wake is called on another thread when it is time for update.
  explicit SoundShare(std::function<void()> wake, Devices devices = realDevices());
  ~SoundShare();

  // What the other computer plays.
  void listen(bool on, net::Link& link);
  // Stops everything that only a computer may do that uses this one.
  void stopForThem();
  // The same until it goes on.
  void pauseForThem(bool on);
  // Whether it may hear what plays here.
  void allowSystem(bool on);
  // Whoever is in a call with us must not hear themselves in what plays here.
  void setInCall(bool on);
  // Sends the microphone of this one.
  void speak(bool on);

  // False if the message is about something else.
  bool on(net::ByteView message);
  // mayUseUs is whether the other computer may use this one.
  void onDatagram(net::ByteView data, bool mayUseUs);
  void update(net::Link& link);

private:
  struct Outgoing;
  struct Incoming;

  void applySystem();

  std::function<void()> wake_;
  Devices devices_;
  bool listens_{};
  bool isWanted_{}; // What this one plays.
  bool isPaused_{};
  bool allowsSystem_{true};
  bool isInCall_{};
  std::unique_ptr<Outgoing> system_;
  std::unique_ptr<Outgoing> microphone_;
  std::unique_ptr<Incoming> fromSystem_;
  std::unique_ptr<Incoming> fromMicrophone_;
};

} // namespace session
