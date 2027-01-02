#pragma once

#include "settings.hpp"
#include "trouble.hpp"

#include <net/endpoint.hpp>
#include <session/chat.hpp>
#include <session/commands.hpp>
#include <session/file_share.hpp>
#include <session/invitation.hpp>
#include <session/meeting.hpp>
#include <session/ports.hpp>
#include <session/session.hpp>
#include <session/voice_call.hpp>

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace app {

// Nobody has registered it with IANA.
inline constexpr std::uint16_t kPort = 48650;

enum class Stage : std::uint8_t {
  away,     // No connection.
  calling,  // Trying to make one.
  typeCode, // Pairing. The other computer shows a code.
  showCode, // Pairing. The other computer asks for this code.
  waiting,  // Pairing. For the other person.
  connected,
};

// What leads to another computer. The first is the best.
enum class Path : std::uint8_t {
  local,
  direct, // Through the internet, and through the routers of both.
  tailscale,
  relay,
};

// How we want to use another computer. Goes on after the connection was lost.
struct Use {
  std::optional<std::uint32_t> screen{}; // The main one if empty.
  bool show{true};
  bool visible{true}; // Whether anyone can see the window. If not, no video comes.
  bool paused{};
  bool control{true};
  bool clipboard{true};
  bool listen{true};
  bool speak{};
  bool operator==(const Use&) const = default;
};

// Another computer, as it is at one moment.
struct Computer {
  net::Key key{}; // Empty while an address is called that nobody answered yet.
  std::string name{};
  std::string address{}; // Where it is now.
  Path path{};
  bool known{};
  Kind kind{};
  std::chrono::system_clock::time_point lastSeen{}; // When it was connected. Zero for never.
  bool nearby{};
  Stage stage{};
  std::string code{};
  std::vector<session::Said> said{};
  std::vector<session::File> files{};

  // Nothing unless we use it, or want to.
  std::optional<Use> use{};

  // While connected.
  session::Access ours{};   // Whether we may use it.
  session::Access theirs{}; // Whether it may use us.
  session::Pause paused{};  // Of what we see.
  session::Pause pausedForThem{};
  bool watchesUs{};
  bool controlsUs{};
  bool keepsInput{}; // We do, so it can only look.
  // If it is a program, what it does here now.
  std::optional<session::ElementsHost::Working> working{};
  bool yields{}; // It stopped, because a person has that.
  // What it waits for, because it may not do it.
  bool wantsScreen{};
  bool wantsInput{};
  bool wantsShare{};
  std::string wantsShell{}; // The command.
  std::optional<session::PortHost::Wanted> wantsPort{};
  std::optional<std::uint16_t> wayToPhone{}; // A port here that leads to the phone itself.
  std::vector<std::uint16_t> openPorts{};    // Here, that lead there.
  std::map<std::uint16_t, session::PortGuest::Port> portsThere{}; // That lead here.
  std::vector<std::string> commands{};                            // That it runs here now.
  std::optional<bool> staysAwake{};
  std::optional<session::About> about{}; // Nothing until it told, or if it is too old for that.
  std::vector<video::Screen> screens{};
  std::uint32_t watched{};
  session::Dark dark{};
  std::optional<bool> mayControl{};
  bool mayUseMouse{true}; // If it may control, maybe only one of them.
  bool mayUseKeys{true};
  // For a program. False while a person there has what it was using.
  bool isOurTurn{true};
  std::shared_ptr<const desktop::Pointer> pointer{}; // What it looks like.
  std::optional<session::SeenPointer> pointerAt{};   // Nothing if it is in the pictures.
  std::chrono::microseconds roundTrip{};
  session::ViewerStatistics video{};
  double megabits{}; // That the network carries, per second.
  Trouble trouble{};
  bool operator==(const Computer&) const = default;
};

// Something that the user should know, and cannot see anywhere else.
struct Notice {
  enum class What : std::uint8_t {
    noAnswer,
    notPaired, // Another code, or the other person did not want to.
    itself,    // Someone tried to add this computer on itself.
    forgotten, // By the other computer, so this one did the same.
    refused,   // We may not use the other computer.
    ended,     // We did, until someone ended it there.
    said,      // The other computer wrote something.
    offered,   // It wants to send a file.
    notSent,   // There is no such file, or no connection.
    runs,      // It started a command here.
    opened,    // A port here.
    hung,      // The connection did, and clicks that came too late were left out.
    declinedCall,
    noAnswerToCall,
    missedCall,
    mutedInCall, // We were, by someone.
  };
  What what{};
  net::Key key{}; // Empty if no computer answered.
  std::string computer{};
  std::string command{};
  std::uint16_t port{};
};

// What a node knows, at one moment.
struct View {
  std::vector<Computer> computers{};
  Settings settings{};
  bool isClosed{};
  session::CallView call{};
};

// This computer. Stays connected to every other one that it is paired with, as long
// as that one can be reached. For one thread.
class Node {
public:
  struct Parts {
    // Something in it changed.
    std::function<void(View)> onView;
    // Called on other threads.
    std::function<void(const net::Key&, video::Picture)> onPicture;
    std::function<void(clipboard::Content)> onCopied;
    // Store these before it returns.
    std::function<void(const Settings&)> onSettings;
    std::function<void(const net::Key&, const session::Talk&)> onTalk;
    std::function<void(const Notice&)> onNotice;
    // Something changed about a command on another computer.
    std::function<void(const net::Key&, const session::Order&)> onOrder{};
    // Those that were on their way when this computer stopped, and to store them when they change.
    using Files = std::vector<session::UnfinishedFile>;
    std::map<net::Key, Files> files{};
    std::function<void(const net::Key&, const Files&)> onFiles{};
    // Remembers a command of another computer for good. False if it was there already.
    std::function<bool(const session::CommandId&)> isFirstTime = [](const auto&) { return true; };
    // This can take long. Calls done later, on the thread of the node.
    using Done = std::function<void(const std::vector<net::Address>&)>;
    std::function<void(const std::string& host, std::uint16_t port, Done done)> lookUp{};
    // Replaced in tests.
    std::uint16_t portOfOthers{kPort};
    std::function<session::Session::Parts()> session = [] { return session::Session::Parts{}; };
    shell::Start startCommand = shell::start;
    sound::Call::Devices callDevices{};
    bool takesCalls{true}; // Not where nobody could talk.
    // This one uses other computers for a model, and lets people there go first.
    bool isProgram{};
  };
  using Talks = std::map<net::Key, session::Talk>;
  Node(std::unique_ptr<net::Wire> wire, Settings settings, Talks talks, Parts parts);
  ~Node();
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;
  [[nodiscard]] const Settings& settings() const { return settings_; }

  // Does what there is to do. If that is nothing, waits until there is something,
  // or until another thread calls wake.
  void run();
  void wake() { endpoint_.wake(); }
  // Before the end, so that others do not have to find out.
  void sayGoodbye();

  void changeSettings(const std::function<void(Settings&)>& change);
  // Repeat discovery while the list is open. A manual refresh sends a new request now.
  void look(bool active = true);

  // By name or address, or one that is nearby.
  void pair(const std::string& host);
  void pair(const net::Key& key);
  // Lets one other computer pair without a code until then. It may do nothing here yet.
  using Invited = std::function<void(const session::Invitation&)>;
  void invite(std::vector<std::string> addresses, std::chrono::seconds time, const Invited& done);
  // The one that invited may do nothing here either, but does not have to ask before it asks
  // for something.
  // Someone from somewhere else has an invitation, or came with one.
  // Whether anyone may come through the relay.
  [[nodiscard]] bool isExpecting() const;
  // Where this computer waits. Paired ones hear of it, and remember it.
  void setMeetingPlace(session::MeetingPlace place);
  void join(const session::Invitation& invitation);
  // Lets the computer that made the invitation use another one too, as much as this one may
  // there. Does nothing while that one is away.
  void share(const net::Key& key, const session::Introduction& introduction);
  void refuseShare(const net::Key& key);
  // Lets that computer use a phone that is connected to this one. With the key of this computer,
  // it gets it itself.
  void bring(const net::Key& key, const session::Session::Brought& phone);
  // Runs a command there, as soon as that computer can be reached and someone there allows it.
  // With an id that is known already it only follows that one.
  void run(const net::Key& key, const session::CommandId& id, const shell::Wish& wish);
  void stopCommand(const net::Key& key, const session::CommandId& id);
  void refuseShell(const net::Key& key);
  // Opens a port on the localhost of that computer that leads to one here, once someone there
  // allows it. It closes when nobody uses it for a while.
  void openPort(const net::Key& key, std::uint16_t number, const session::PortGuest::Port& port);
  void closePort(const net::Key& key, std::uint16_t number);
  void refusePort(const net::Key& key);
  // While pairing. An empty key is for a computer that did not answer yet.
  void enter(const net::Key& key, const std::string& code);
  void approve(const net::Key& key);
  void cancel(const net::Key& key);
  // The other computer does the same, as soon as it can be reached.
  void forget(net::Key key);
  // Tries at once to reach a computer that is away, or on the route that is set now.
  void refresh(const net::Key& key);

  // Asks for it, as soon as the other computer can be reached. Then goes on until
  // stopUsing, or until someone there ends it.
  void use(const net::Key& key);
  // Does nothing if it is not used.
  void changeUse(const net::Key& key, const std::function<void(Use&)>& change);
  void stopUsing(const net::Key& key);

  // Nobody can use this computer while it is closed, whatever they may do otherwise.
  void close(bool on);

  // For the other direction. It can be ended with an answer, too.
  void answer(const net::Key& key, bool allowed);
  void pauseForThem(const net::Key& key, bool on);
  void stopShowing(const net::Key& key);
  // Keeps the mouse and the keyboard for whoever sits here, also when the other computer
  // connects again. It ends when it is allowed anew.
  void keepInput(const net::Key& key, bool on);
  // From a program that uses this computer, or gives it back.
  void yield(const net::Key& key, bool on);
  // The same for all programs on a computer that we use.
  void takeOver(const net::Key& key, bool on);
  // For a program: the person there told it to.
  void goOn(const net::Key& key);

  // Asks someone there into our call. It begins with the first one who joins.
  void ringUp(const net::Key& key);
  void answerCall(const net::Key& key, bool joins);
  void leaveCall();
  void muteInCall(bool on);
  // Someone else, for everyone.
  void muteOther(std::uint64_t id);

  // Asks the other computer not to sleep, from now on or until it is asked again.
  void keepAwake(const net::Key& key, bool on);

  // Uses the mouse and the keyboard there, if it may.
  using Control = std::function<void(session::Controller&, net::Link&)>;
  void control(const net::Key& key, const Control& use);
  // Calls it once all that came of the input so far was given to onPicture, with whether the
  // screen is calm now. Never if the connection ends before that.
  using OnSettled = std::function<void(bool isCalm)>;
  void settle(const net::Key& key, std::chrono::milliseconds calm, std::chrono::milliseconds most,
              OnSettled done);
  // The same with the answer to a question about what is in the windows there.
  using Ask = std::function<std::uint32_t(session::ElementsGuest&, net::Link&)>;
  using OnAnswer = std::function<void(const session::ElementsGuest::Content&)>;
  void ask(const net::Key& key, const Ask& question, OnAnswer done);

  // Arrives when the other computer can be reached.
  void say(const net::Key& key, std::string text);
  void clearTalk(const net::Key& key);

  void offerFile(const net::Key& key, const std::filesystem::path& path);
  void acceptFile(const net::Key& key, std::uint32_t id, const std::filesystem::path& path);
  // Declines or cancels it.
  void stopFile(const net::Key& key, std::uint32_t id, bool sending);

  void setScreens(std::vector<video::Screen> screens);
  // Others hear of it. The last two are whether the system lets us do that.
  void setStatus(const desktop::Status& status, bool seesScreen, bool usesInput);
  // Whether this computer is on Wi-Fi with 2.4 GHz.
  void setSlowWifi(bool on);
  // To every computer that we use, or that uses us.
  void sendCopied(const clipboard::Content& content);

private:
  struct Peer;
  struct Call;
  struct Nearby {
    std::string name;
    net::Address address;
    net::Time at;
  };

  void handle(net::EndpointEvent& event, net::Time now);
  void onConnected(const net::Connected& connected);
  void onClosed(net::LinkId id, net::Time now);
  void onFound(const net::Found& found, net::Time now);
  // Whether another route would be better than the one of this connection.
  [[nodiscard]] bool shouldMove(const Peer& peer) const;
  // By either of the two. Then nothing should interrupt it.
  [[nodiscard]] bool isInUse(const Peer& peer) const;
  [[nodiscard]] static bool mayUse(const Known& known, const net::Address& address);
  [[nodiscard]] bool mayCall(const net::Key& key, const net::Address& address);
  void call(const net::Key& key, bool pairs);
  void callHosts(const std::string& name, const std::optional<net::Key>& key,
                 const std::vector<std::string>& hosts, bool pairs);
  void callAddresses(Call& call, const std::vector<net::Address>& addresses);
  void progress(Peer& peer);
  void startSession(Peer& peer);
  [[nodiscard]] bool mayMeet(const Known& known) const;
  void rememberMeeting(const Peer& peer);
  void offer(const Peer& peer);
  void remember(const Peer& peer);
  // Pairs with whom it brought, if it may do that.
  void followIntroduction(Peer& peer);
  void joinPhone(const session::Session::Brought& phone, const net::Key& by,
                 const net::Address& place);
  void forgetEnded();
  // While there is only the relay, both tell each other where else they may be reached.
  void findDirectWays();
  session::CommandHost& commandsOf(const net::Key& key);
  // As the settings say.
  void takeFromShared(const Settings& before);
  void allowCommands();
  void updateCommands();
  session::PortHost& portsOf(const net::Key& key);
  void allowPorts();
  // Returns when to call it again.
  net::Time updatePorts(net::Time now);
  [[nodiscard]] std::string nameOf(const Peer& peer);
  [[nodiscard]] bool sharesClipboard(const Peer& peer) const;
  // Whether it has one that is good. Then it is used up.
  [[nodiscard]] bool isInvited(const Peer& peer);
  void onReceived(Peer& peer, const net::Event& event, net::Link& link, net::Time now);
  void onSession(Peer& peer, const net::Event& event, net::Link& link, net::Time now);
  void applyUse(Peer& peer);
  // Returns when to call it again.
  // Drops neighbours that stopped answering. Gives when the next one is due.
  net::Time forgetNearby(net::Time now);
  void tellWhoMoved(Peer& peer);
  net::Time updateCall(net::Time now);
  void saveFiles(const net::Key& key);
  void tellNews(session::VoiceCall::News news, const net::Key& key);
  net::Time callAgain(net::Time now);
  void drop(net::LinkId id);
  Peer* find(const net::Key& key);
  // Of a connection that was agreed on.
  net::Link* linkTo(const net::Key& key);
  [[nodiscard]] std::vector<Computer> describe();
  // Returns when to call it again.
  net::Time publish(net::Time now);

  Parts parts_;
  Settings settings_;
  net::Key own_;
  net::Endpoint endpoint_;
  void tellAbout(Peer& peer, net::Link& link) const;
  // To everyone who sees this computer.
  void tellWhoWorks(net::Time now);
  // Once a second into the journal, how each connection does that someone uses. Returns when to
  // call it again.
  net::Time noteUse(net::Time now);
  net::Time noteAt_{};

  std::vector<video::Screen> screens_;
  desktop::Status status_;
  bool seesScreen_{};
  bool usesInput_{};
  bool isOnSlowWifi_{};
  session::MeetingPlace meeting_;
  std::set<net::Key> keepsInput_; // From these.
  std::map<net::LinkId, std::unique_ptr<Peer>> peers_;
  std::vector<std::unique_ptr<Call>> calls_;
  std::map<net::Key, Use> uses_;
  std::map<net::Key, net::Time> invitations_;                    // By their secret, and until when.
  std::map<net::Key, std::unique_ptr<session::PortHost>> ports_; // Here.
  std::map<net::Key, std::uint16_t> waysToPhones_;               // Some of those.
  std::map<net::Key, std::unique_ptr<session::PortGuest>> doors_; // There.
  std::map<net::Key, Nearby> found_;
  net::Time lookAgainAt_{net::Time::max()};
  std::uint64_t network_{};
  std::map<net::Key, session::Chat> chats_;
  std::map<net::Key, session::FileShare> files_;
  std::map<net::Key, std::vector<session::UnfinishedFile>> savedFiles_;
  std::map<net::Key, std::unique_ptr<session::CommandHost>> commands_; // That run here.
  std::map<net::Key, session::CommandGuest> orders_;                   // That run there.
  // What goes on for another computer that uses us, when its connection was lost.
  struct Allowed {
    net::Time until;
    bool paused{};
  };
  std::map<net::Key, Allowed> allowed_;
  std::map<net::Key, net::Time> callAgainAt_;
  bool isClosed_{};
  // The program that uses this computer now, and whether it waits for a person.
  std::string working_;
  bool waits_{};
  session::VoiceCall call_;
  session::CallView callView_;
  bool changed_{true};
  net::Time published_{};
};

[[nodiscard]] std::string_view nameOf(Path path);

// What people and programs call a computer. Short, but no two are the same.
[[nodiscard]] std::string idOf(const net::Key& key);

} // namespace app
