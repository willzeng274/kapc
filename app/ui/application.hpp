#pragma once

#include "../node_thread.hpp"
#include "../view/program.hpp"

#include <clipboard/clipboard.hpp>
#include <desktop/power.hpp>
#include <desktop/virtual_screen.hpp>

#include <QObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTimer>

#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace ui {

// The program: its windows, and what this computer does for others.
class Application final : public QObject {
  Q_OBJECT
public:
  struct Options {
    std::filesystem::path folder; // Where it stores everything.
    std::uint16_t port{app::kPort};
    std::uint16_t portOfOthers{app::kPort};
    // Replaced in tests.
    std::function<session::Session::Parts()> session = [] { return session::Session::Parts{}; };
    std::function<std::vector<video::Screen>()> screens = video::screens;
  };
  explicit Application(Options options);
  ~Application() override;

  [[nodiscard]] view::Program& program() { return program_; }
  [[nodiscard]] QQuickWindow* window() const { return window_; }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  [[nodiscard]] app::Node::Parts parts();
  void showPictures();
  void lookAfterClipboard();
  void lookAfterDesktop();

  const Options options_;
  view::Program program_;
  view::Tailnet tailnet_;

  // The newest that was not shown yet. From other threads.
  std::mutex mutex_;
  std::map<net::Key, video::Picture> pictures_;

  std::unique_ptr<app::NodeThread> node_;
  clipboard::Clipboard clipboard_;
  std::optional<bool> awakeWithScreen_;
  std::unique_ptr<desktop::StayAwake> awake_;
  std::unique_ptr<desktop::VirtualScreen> virtualScreen_;
  std::vector<video::Screen> screens_;
  QTimer clipboardTimer_;
  QTimer desktopTimer_;
  QQmlApplicationEngine engine_;
  QQuickWindow* window_{};
};

} // namespace ui
