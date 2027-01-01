#pragma once

#include "../desk.hpp"
#include "../node_thread.hpp"
#include "../phones.hpp"
#include "../requests.hpp"
#include "../view/program.hpp"
#include "hover.hpp"

#include "updates.hpp"

#include <input/stop_key.hpp>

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
    std::shared_ptr<attached::Devices> attached = std::make_shared<attached::Devices>();
    std::function<std::vector<video::Screen>()> screens = video::screens;
    app::Requests::Needs needs = desktop::needs;
    sound::Call::Devices callDevices{};
    bool usesTailscale{true}; // The one on this computer, to find devices.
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
  void invite();
  void saveLog();
  void look();

  const Options options_;
  view::Program program_;
  view::Tailnet tailnet_;

  // The newest that was not shown yet. From other threads.
  std::mutex mutex_;
  std::map<net::Key, video::Picture> pictures_;

  std::unique_ptr<app::NodeThread> node_;
  std::unique_ptr<app::Desk> desk_;
  std::unique_ptr<app::Phones> phones_;
  HoverGuard hover_;
  app::Requests requests_;
  std::vector<desktop::Permission> needed_;
  bool isQuiet_{true}; // Nothing would be disturbed by a restart.
  Updates updates_;
  QTimer lookTimer_;
  QTimer phonesTimer_;
  QTimer inviteTimer_;
  input::StopKey stopKey_;
  QQmlApplicationEngine engine_;
  QQuickWindow* window_{};
};

} // namespace ui
