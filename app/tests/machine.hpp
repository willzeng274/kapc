#pragma once

#include "moving.hpp"
#include "node.hpp"

#include <world.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

// A computer in a made up world, with everything that a node needs. What it stores
// survives a crash, and nothing else does.
class Machine {
public:
  Machine(World& world, const std::string& name);
  ~Machine();
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  void start();
  void stop();  // As a user would.
  void crash(); // Nobody is told.
  [[nodiscard]] bool isRunning() const { return node_ != nullptr; }

  // Waits at the relay, also after it starts again.
  void waitAtRelay();

  // Wakes it, as its thread does for everything that it is told.
  app::Node& node() {
    node_->wake();
    return *node_;
  }
  [[nodiscard]] net::Key key() const;
  [[nodiscard]] std::string address() const { return std::to_string(host_); }
  [[nodiscard]] std::string tailnetAddress() const;
  [[nodiscard]] World::Host host() const { return host_; }

  // What it knows about another one. Empty if that is nothing.
  [[nodiscard]] app::Computer sees(const Machine& other) const;
  [[nodiscard]] bool wasTold(app::Notice::What what) const;

  app::Settings settings;
  app::Node::Talks talks;
  std::map<net::Key, app::Moving> files; // On their way, as they are stored.
  app::View view;
  std::vector<app::Notice> notices;
  std::function<void()> onView = [] {};
  std::function<void(const app::Notice&)> onNotice = [](const auto&) {};
  std::optional<clipboard::Content> copied;

  // A command here, which writes and ends when a test wants that.
  struct Running {
    std::string text;
    std::string output{}; // Not taken yet.
    std::optional<shell::Ended> ended{};
    bool isGone{};
  };
  std::vector<std::shared_ptr<Running>> commands; // All that were ever started.
  std::set<session::CommandId> started;           // Survives a crash, too.
  std::map<session::CommandId, session::Order> orders;

  // What others do here now.
  int watching{}; // How many look at a screen.
  bool controlled{};
  bool showsPointer{}; // In the newest pictures.
  std::set<input::Key> keysDown;
  std::vector<input::Key> pressed; // All that were, in their order.
  std::set<input::Button> buttonsDown;

  // In a call. Real sound has tests of its own.
  int hears{}; // How much plays, such as the call and the bell.
  bool isMicrophoneOpen{};

  // The mouse pointer. Nothing as with Wayland.
  std::optional<desktop::PointerPlace> pointer;
  std::optional<desktop::Pointer> pointerShape;

  // From the next start on, until it waits there again.
  void leaveRelay() { waitsAtRelay_ = false; }

private:
  bool waitsAtRelay_{};
  class Hands;
  [[nodiscard]] session::Session::Parts parts();

  std::unique_ptr<input::Injector::Seat> seat_;
  World& world_;
  World::Host host_;
  std::unique_ptr<app::Node> node_;
};
