#pragma once

#include "../node.hpp"
#include "main_page.hpp"
#include "session_window.hpp"
#include "window.hpp"

#include <clipboard/clipboard.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>

namespace app {

// The program: its windows, and what this computer does for others.
class Application {
public:
  Application(std::filesystem::path settingsFile, std::uint16_t port);
  ~Application();

  // Until the user quits.
  void run();

private:
  Node::Parts parts(std::uint16_t port);
  void handle(const SDL_Event& event);
  void refresh();
  void updateSessions();
  void lookAfterDesktop();
  void lookAfterClipboard();
  void makeTray();
  // Makes the loop go on. From any thread.
  void wake() const;

  std::filesystem::path settingsFile_;
  Uint32 wakeEvent_{};
  Window main_;

  // What other threads leave here. Before the node, because it starts at once.
  std::atomic<bool> changed_{true}; // In what the node knows.
  std::mutex mutex_;                // For the rest.
  std::string problem_;
  Uint64 problemUntil_{};
  std::map<net::Key, video::Picture> pictures_;
  std::map<net::Key, bool> released_;
  std::optional<clipboard::Content> copied_;

  Node node_;
  MainPage page_;
  Model model_;
  std::map<net::Key, std::unique_ptr<SessionWindow>> sessions_;
  clipboard::Clipboard clipboard_;
  std::unique_ptr<desktop::StayAwake> awake_;
  std::unique_ptr<desktop::VirtualScreen> virtualScreen_;
  std::vector<video::Screen> screens_;
  std::set<net::Key> told_; // Whose request the user has seen.
  SDL_Tray* tray_{};
  bool running_{true};
  Uint64 lookedAt_{};
};

} // namespace app
