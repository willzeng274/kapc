#pragma once

#include "settings.hpp"

#include <net/endpoint.hpp>
#include <session/meeting.hpp>
#include <session/session.hpp>

#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace app {

inline constexpr std::uint16_t kPort = 48650;

enum class Stage : std::uint8_t {
  away,     // No connection.
  calling,  // Trying to make one.
  typeCode, // Pairing. The other computer shows a code.
  showCode, // Pairing. The other computer asks for this code.
  waiting,  // Pairing. For the other person.
  connected,
};

// Another computer, as it is at one moment.
struct Computer {
  net::Key key{}; // Empty while an address is called that nobody answered yet.
  std::string name{};
  std::vector<std::string> addresses{};
  bool known{};
  bool withoutAsking{};
  bool nearby{};
  Stage stage{};
  std::string code{};

  // While connected.
  session::Access ours{};   // Whether we may use it.
  session::Access theirs{}; // Whether it may use us.
  bool isUsed{};            // By us, or we are waiting to.
  bool controlsUs{};
  std::vector<video::Screen> screens{};
  std::uint32_t watched{};
  std::optional<bool> mayControl{};
  std::shared_ptr<const desktop::Pointer> pointer{};
  std::vector<session::Said> said{};
  std::vector<session::File> files{};
  std::chrono::microseconds roundTrip{};
  std::chrono::microseconds delay{}; // Of the picture.
  double megabits{};                 // That the network carries, per second.
};

// How we want to use another computer. Goes on after the connection was lost.
struct Use {
  std::optional<std::uint32_t> screen{}; // The main one if empty.
  bool watch{true};                      // Not while nobody can see the window.
  bool control{true};
  bool listen{true};
  bool speak{};
};

// This computer, with its connections to all others. Works on its own thread.
// Everything here can be called from any thread.
class Node {
public:
  struct Parts {
    // Called on other threads. Something in view changed.
    std::function<void()> onChange;
    std::function<void(const net::Key&, video::Picture)> onPicture;
    std::function<void(clipboard::Content)> onCopied;
    std::function<void(const Settings&)> onSettings; // Save them.
    // The computer with this name does not answer, or the code was wrong.
    std::function<void(const std::string& name)> onFailed;
    // Replaced in tests.
    std::uint16_t port{kPort};
    std::uint16_t portOfOthers{kPort};
    std::function<session::Session::Parts()> session = [] { return session::Session::Parts{}; };
  };
  // Throws if another program uses the port.
  Node(Settings settings, Parts parts);
  ~Node();

  [[nodiscard]] std::vector<Computer> computers() const;
  [[nodiscard]] Settings settings() const;
  void changeSettings(std::function<void(Settings&)> change);
  // Looks for computers on the local network.
  void look();

  // By name or address, to pair or because it has a new one.
  void call(const std::string& host);
  void call(const net::Key& key);
  void hangUp(const net::Key& key);

  // While pairing.
  void enter(const net::Key& key, const std::string& code);
  void approve(const net::Key& key);

  void use(const net::Key& key, const Use& use);
  void stopUsing(const net::Key& key);
  void answer(const net::Key& key, bool allowed);

  // For everything else that happens in a connection. Does nothing if there is none.
  using Act = std::function<void(session::Session&, net::Link&)>;
  void act(const net::Key& key, Act act);

  void setScreens(std::vector<video::Screen> screens);
  // To every computer that we use, or that uses us.
  void sendCopied(clipboard::Content content);

private:
  struct Peer;
  struct Call;
  struct Inbox;
  struct Nearby {
    std::string name;
    net::Address address;
    net::Time at;
  };

  void run();
  void post(std::function<void()> task);
  void handle(net::EndpointEvent& event, net::Time now);
  void onConnected(const net::Connected& connected);
  void onClosed(net::LinkId id, net::Time now);
  void onFound(const net::Found& found, net::Time now);
  void callHosts(const std::string& name, const std::optional<net::Key>& key,
                 const std::vector<std::string>& hosts);
  void callAddresses(Call& call, const std::vector<net::Address>& addresses);
  void progress(Peer& peer);
  void startSession(Peer& peer);
  void remember(const Peer& peer);
  void applyUse(Peer& peer);
  void callAgain(net::Time now);
  void drop(net::LinkId id);
  Peer* find(const net::Key& key);
  [[nodiscard]] std::vector<Computer> describe();
  void publish(net::Time now);

  Parts parts_;
  net::Endpoint endpoint_;
  std::shared_ptr<Inbox> inbox_;

  // Only used by the thread.
  Settings settings_;
  std::vector<video::Screen> screens_;
  std::map<net::LinkId, std::unique_ptr<Peer>> peers_;
  std::vector<std::unique_ptr<Call>> calls_;
  std::map<net::Key, Use> uses_;
  std::map<net::Key, Nearby> found_;
  std::map<net::Key, std::vector<session::Said>> said_; // While there is no session.
  std::map<net::Key, net::Time> allowedUntil_;
  std::map<net::Key, net::Time> callAgainAt_;
  bool changed_{true};
  net::Time published_{};

  mutable std::mutex mutex_; // For the two below.
  std::vector<Computer> view_;
  Settings settingsView_;

  std::thread thread_;
};

} // namespace app
