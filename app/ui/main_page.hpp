#pragma once

#include "../node.hpp"
#include "window.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace app {

// What the pages show, as it is at one moment.
struct Model {
  std::vector<Computer> computers;
  Settings settings;
  std::string problem; // The last thing that did not work, for the user.
};

// SDL gives paths in UTF-8 everywhere.
[[nodiscard]] inline std::filesystem::path toPath(const std::string& utf8) {
  return {std::u8string{utf8.begin(), utf8.end()}};
}

// The content of the main window: all computers on the left, and one of them, or
// the settings, on the right.
class MainPage {
public:
  // SDL shows the dialogs, so it needs the window.
  MainPage(Node& node, SDL_Window* window) : node_{node}, window_{window} {}

  void draw(const Model& model);
  void select(const net::Key& key) {
    selected_ = key;
    showsSettings_ = false;
  }
  void showSettings(const Model& model) {
    showsSettings_ = true;
    name_ = model.settings.name;
  }
  // A file that was dropped on the window.
  void drop(const std::string& path);

private:
  void drawList(const Model& model);
  void drawAddress();
  void drawRequests(const Model& model);
  void drawComputer(const Computer& computer);
  void drawPairing(const Computer& computer);
  void drawConnected(const Computer& computer);
  void drawFiles(const Computer& computer);
  void drawMessages(const Computer& computer);
  void drawSettings(const Model& model);

  Node& node_;
  SDL_Window* window_;
  net::Key selected_{};
  bool showsSettings_{};
  std::string address_;
  std::string code_;
  std::string message_;
  std::string name_;
  std::size_t messagesSeen_{};
};

} // namespace app
