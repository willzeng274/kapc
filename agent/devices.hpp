#pragma once

#include <node_thread.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace agent {

using app::idOf;

// Something that the agent should read, such as that a person has to allow something.
class Problem : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct Point {
  // From 0 at the left and top to 1 at the right and bottom of the screen.
  double x{};
  double y{};
};

// The devices of one person, for one agent. Every function waits until it is done, or throws
// a Problem. From any thread.
class Devices {
public:
  struct Options {
    std::uint16_t port{};
    app::Settings settings{};
    std::function<void(const app::Settings&)> onSettings;
    std::uint16_t portOfOthers{app::kPort};
    bool usesRelay{true};
    // How long to wait for a person or a slow network.
    std::chrono::milliseconds patience{20'000};
    // A screen that did not change for so long is done with what happened before.
    std::chrono::milliseconds calm{250};
    // The person at the device sees that someone uses it, so it should not go on for nothing.
    std::chrono::milliseconds idle{60'000};
  };
  explicit Devices(Options options);

  [[nodiscard]] std::vector<app::Computer> list();
  // The same for each way to call a device. Empty if there is no such device.
  [[nodiscard]] std::string idFor(const std::string& device);
  // Lets the agent that made the invitation use a device too. Nothing for as long as this one.
  struct Share {
    session::Invitation invitation;
    session::May may;
    std::optional<std::chrono::hours> time;
  };
  // False if the person there is asked first.
  bool share(const std::string& device, const Share& share);
  // Starts a command there, or finds the one with this id. Returns when it is over, waits for
  // someone who allows it, or after this time. It goes on then.
  [[nodiscard]] session::Order run(const std::string& device, const session::CommandId& id,
                                   const shell::Wish& wish, std::chrono::seconds patience);
  void stopCommand(const std::string& device, const session::CommandId& id);
  // Opens a port on its localhost that leads to one here. Returns once someone there has to
  // allow it, or it is open or never will be.
  [[nodiscard]] session::PortGuest::State openPort(const std::string& device, std::uint16_t port,
                                                   const session::PortGuest::Port& wanted);
  void closePort(const std::string& device, std::uint16_t port);
  // Good for one device and an hour.
  [[nodiscard]] session::Invitation invite(std::vector<std::string> addresses);
  void forget(const std::string& device);

  // As it is once nothing moves any more, or after a while.
  [[nodiscard]] video::Picture look(const std::string& device, std::optional<std::uint32_t> screen);
  // The newest that there is, without waiting for anything.
  [[nodiscard]] std::optional<video::Picture> newest(const std::string& device);
  void move(const std::string& device, const Point& to);
  void click(const std::string& device, const Point& at, input::Button button, int times);
  void drag(const std::string& device, const Point& from, const Point& to);
  // What is in the windows. The person there allows it together with the screen.
  [[nodiscard]] std::vector<elements::Window> windows(const std::string& device);
  [[nodiscard]] elements::Tree read(const std::string& device, std::uint32_t window);
  // With an element of a window that was read before.
  void act(const std::string& device, std::uint32_t window, std::uint32_t element,
           elements::Act what, const std::string& text = {});
  // A window as it looks now, also behind others.
  [[nodiscard]] image::Image look(const std::string& device, std::uint32_t window);
  // The mouse and the keyboard only for this window. The person goes on with their own.
  using Use = session::ElementsGuest::Use;
  void use(const std::string& device, std::uint32_t window, const Use& what);
  // A person can take over what the agent uses. False if they still have it after this time.
  [[nodiscard]] bool awaitTurn(const std::string& device, std::chrono::milliseconds most);
  // The person said that it may go on.
  void goOn(const std::string& device);
  // Presses keys only while that element has the keyboard. A secret only goes into a password
  // field.
  void type(const std::string& device, std::uint32_t window, std::uint32_t element,
            const std::string& text, bool isSecret);
  // The device looks by itself, so that nothing is too late because of the network.
  using Wanted = session::ElementsGuest::Wanted;
  using Awaited = session::ElementsGuest::Awaited;
  [[nodiscard]] Awaited await(const std::string& device, const Wanted& wanted);
  // Waits until the picture is as someone wants it. False if none was in time.
  using IsWanted = std::function<bool(const video::Picture& now)>;
  [[nodiscard]] bool awaitPicture(const std::string& device, std::chrono::milliseconds most,
                                  const IsWanted& isWanted);
  // In steps of a mouse wheel.
  void scroll(const std::string& device, const Point& at, int right, int down);
  void write(const std::string& device, const std::string& text);
  // All at once, and then up in the other order.
  void press(const std::string& device, const std::vector<input::Key>& keys);
  // Until it is used again. Otherwise this happens some time after the last use.
  void stop(const std::string& device) { stop(keyOf(device)); }
  void stopIdle();

private:
  struct Seen {
    std::optional<video::Picture> picture;
    net::Time at{};
    net::Time inputAt{}; // The last that was done there.
    int sinceInput{};    // Pictures.
  };

  // Someone who waits for a command. The node keeps its output.
  struct Waiting {
    session::CommandId id{};
    std::optional<session::Order> order{};
  };

  // By name or the start of its id. The lock has to be held.
  [[nodiscard]] const app::Computer& find(const std::string& device) const;
  [[nodiscard]] net::Key keyOf(const std::string& device);
  void stop(const net::Key& key);
  // Waits until it may see the screen, or also use the mouse and the keyboard.
  void use(const net::Key& key, bool controls);
  void control(const std::string& device,
               std::function<void(session::Controller&, net::Link&, std::uint32_t)> what);
  // Whether the screen is calm now. Nothing if there was no answer.
  std::optional<bool> settle(const net::Key& key, std::unique_lock<std::mutex>& lock);
  // Waits that much longer than usual.
  [[nodiscard]] session::ElementsGuest::Content
  ask(const net::Key& key, const app::Node::Ask& question, std::chrono::milliseconds longer = {});
  bool waitFor(std::unique_lock<std::mutex>& lock, const std::function<bool()>& happened);

  const Options options_;
  const net::Time startedAt_{net::Clock::now()};
  std::mutex mutex_;
  std::condition_variable changed_;
  app::View view_;
  std::map<net::Key, Seen> seen_;
  std::map<net::Key, net::Time> usedAt_;
  std::set<net::Key> refused_; // Since it was last wanted.
  std::list<Waiting> waiting_;
  app::NodeThread node_; // Last, because it uses the others.
};

} // namespace agent
