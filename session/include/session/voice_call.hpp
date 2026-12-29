#pragma once

#include <net/address.hpp>
#include <net/link.hpp>
#include <sound/call.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace session {

// Someone in a call.
struct Speaker {
  std::uint64_t id{};
  std::string name{};
  bool isMuted{};
  bool speaks{};
  bool operator==(const Speaker&) const = default;
};

// How it is, at one moment.
struct CallView {
  bool isIn{};
  bool isMuted{true};
  bool speaks{};
  std::vector<Speaker> others{};
  std::vector<net::Key> calling{};      // They did not answer yet.
  std::optional<net::Key> ringing{};    // Someone wants us in theirs.
  std::vector<std::string> alreadyIn{}; // That one, besides whoever rings.
  bool operator==(const CallView&) const = default;
};

// The call that this computer is in, if any. Nobody hears anything before they join, and everyone
// joins with the microphone closed.
class VoiceCall {
public:
  enum class News : std::uint8_t { declined, noAnswer, missed, mutedByOther };
  struct Parts {
    std::function<void()> wake;
    // Nothing while there is no connection.
    std::function<net::Link*(const net::Key&)> linkTo;
    std::function<void(News, const net::Key&)> onNews;
    sound::Call::Devices devices{};
  };
  VoiceCall(const net::Key& own, Parts parts);
  ~VoiceCall();

  void setName(std::string name) { name_ = std::move(name); }

  // Asks someone into our call, which begins if there is none.
  void ring(const net::Key& key, net::Time now);
  void answer(const net::Key& key, bool joins, net::Time now);
  void leave();
  void setMuted(bool on);
  void mute(std::uint64_t id);

  [[nodiscard]] CallView view() const;
  // Whether that one hears what we play, and we what they play.
  [[nodiscard]] bool isWith(const net::Key& key) const;

  // False if the message is about something else.
  bool on(const net::Key& from, net::ByteView message, net::Time now);
  void onDatagram(const net::Key& from, net::ByteView data);
  void onConnected(const net::Key& key, net::Time now);
  void onLost(const net::Key& key, net::Time now);
  // Returns when to call it again.
  [[nodiscard]] net::Time update(net::Time now);

  [[nodiscard]] static std::uint64_t idOf(const net::Key& key);

private:
  enum class Stage : std::uint8_t {
    calling, // We did.
    ringing, // They did.
    joined,
    lost, // It was joined, and comes back by itself if the connection does soon.
  };
  struct Other {
    Stage stage{};
    net::Time since{};
    sound::Call::Id sound{};
    std::vector<Speaker> heard{};               // Through that one.
    std::optional<std::vector<Speaker>> told{}; // That one, by us.
  };

  void join(const net::Key& key, bool isIn, net::Time now);
  void remove(const net::Key& key);
  net::Time openCircle(net::Time now);
  // Ends it once there is nobody left.
  void endIfAlone();
  [[nodiscard]] bool isHeard(std::uint64_t id) const;
  [[nodiscard]] std::size_t count(Stage stage) const;
  [[nodiscard]] std::vector<Speaker> heardBy(const net::Key& key) const;
  template <typename Message> void send(const net::Key& to, const Message& message);

  const std::uint64_t own_;
  Parts parts_;
  std::string name_;
  std::map<net::Key, Other> others_;
  std::unique_ptr<sound::Call> sound_; // While anyone is joined.
  sound::Device bell_;                 // While someone rings.
  sound::Call::Id lastSound_{};
  bool isIn_{}; // Otherwise it only passes on what the others say.
  bool isMuted_{true};
  bool speaks_{};
  net::Time tellAt_{};
  std::optional<net::Time> circleSince_;
  void note(net::Time now);
  net::Time noteAt_{};
  int arrived_{}; // Packets, since the last note.
  int left_{};
};

} // namespace session
