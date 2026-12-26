#include "application.hpp"

#include "../talks.hpp"
#include "keys.hpp"
#include "remote_screen.hpp"

#include <QGuiApplication>
#include <QHostInfo>
#include <QQuickWindow>

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace ui {
namespace {

using namespace std::chrono_literals;

// Neither screens nor macOS's clipboard tell when they change.
constexpr auto kLookAfterDesktop = 1s;
constexpr auto kLookAfterClipboard = 200ms;

} // namespace

Application::Application(Options options)
    : options_{std::move(options)}, program_{[this](auto task) { node_->tell(std::move(task)); }} {
  auto loaded = app::load(options_.folder / "settings");
  if (loaded.settings.name.empty()) {
    const auto name = QHostInfo::localHostName().section(QLatin1Char{'.'}, 0, 0);
    loaded.settings.name = name.isEmpty() ? "Computer" : name.toStdString();
    app::save(loaded.settings, options_.folder / "settings");
  }
  program_.preferences()->set(loaded.settings); // Before the first window is drawn.
  node_ = std::make_unique<app::NodeThread>(options_.port, loaded.settings,
                                            app::loadTalks(options_.folder / "messages"), parts());
  if (loaded.isDamaged) {
    program_.say(tr("The settings could not be read, so kapc started with new ones. Pair your "
                    "devices again."),
                 view::Program::MessageKind::Problem);
  }

  connect(&program_, &view::Program::lookAsked, &tailnet_, &view::Tailnet::look);
  connect(&tailnet_, &view::Tailnet::found, &program_, &view::Program::setTailnet);
  clipboardTimer_.setInterval(kLookAfterClipboard);
  connect(&clipboardTimer_, &QTimer::timeout, this, &Application::lookAfterClipboard);
  desktopTimer_.setInterval(kLookAfterDesktop);
  connect(&desktopTimer_, &QTimer::timeout, this, &Application::lookAfterDesktop);
  desktopTimer_.start();
  lookAfterDesktop();

  // As other programs of the system draw it. What Qt does by itself is spaced too widely.
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
  engine_.setInitialProperties({{QStringLiteral("program"), QVariant::fromValue(&program_)}});
  engine_.loadFromModule("kapc.ui", "Main");
  if (engine_.rootObjects().isEmpty()) {
    throw std::runtime_error{"the window cannot be loaded"};
  }
  window_ = qobject_cast<QQuickWindow*>(engine_.rootObjects().constFirst());
  qGuiApp->installEventFilter(this);
}

Application::~Application() {
  qGuiApp->removeEventFilter(this);
  node_.reset(); // It calls the rest of this.
}

// All of these come from the thread of the node, or from others.
app::Node::Parts Application::parts() {
  return {.onView =
              [this](app::View view) {
                QMetaObject::invokeMethod(this,
                                          [this, view = std::move(view)] { program_.set(view); });
              },
          .onPicture =
              [this](const net::Key& key, video::Picture picture) {
                const std::lock_guard lock{mutex_};
                const bool isFirst = pictures_.empty();
                pictures_.insert_or_assign(key, std::move(picture));
                if (isFirst) {
                  QMetaObject::invokeMethod(this, &Application::showPictures);
                }
              },
          .onCopied =
              [this](clipboard::Content content) {
                QMetaObject::invokeMethod(
                    this, [this, content = std::move(content)] { clipboard_.write(content); });
              },
          .onSettings = [file = options_.folder / "settings"](
                            const app::Settings& settings) { app::save(settings, file); },
          .onTalk = [folder = options_.folder / "messages"](
                        const net::Key& key,
                        const session::Talk& talk) { app::saveTalk(key, talk, folder); },
          .onNotice =
              [this](const app::Notice& notice) {
                QMetaObject::invokeMethod(this, [this, notice] { program_.tell(notice); });
              },
          .portOfOthers = options_.portOfOthers,
          .session = options_.session};
}

void Application::showPictures() {
  std::map<net::Key, video::Picture> pictures;
  {
    const std::lock_guard lock{mutex_};
    pictures = std::exchange(pictures_, {});
  }
  for (const auto& [key, picture] : pictures) {
    program_.show(key, picture);
  }
}

void Application::lookAfterClipboard() {
  if (auto content = clipboard_.changed()) {
    node_->tell([content = std::move(*content)](app::Node& node) { node.sendCopied(content); });
  }
}

void Application::lookAfterDesktop() {
  const auto& settings = program_.preferences()->settings();
  const bool isUsed = program_.users()->rowCount() > 0;
  const bool isWanted = std::ranges::any_of(settings.known, &app::Known::wantsUsAwake);
  const auto awake = isUsed || isWanted ? std::optional{isUsed} : std::nullopt;
  if (awake != awakeWithScreen_) {
    awakeWithScreen_ = awake;
    awake_ = awake ? std::make_unique<desktop::StayAwake>(*awake) : nullptr;
  }
  const bool needsScreen = settings.virtualScreen && !desktop::hasMonitor();
  if (needsScreen != (virtualScreen_ != nullptr)) {
    virtualScreen_ = needsScreen ? std::make_unique<desktop::VirtualScreen>() : nullptr;
  }
  if (auto screens = options_.screens(); screens != screens_) {
    screens_ = screens;
    node_->tell([screens = std::move(screens)](app::Node& node) { node.setScreens(screens); });
  }
  // Only then does anyone want to know what is copied.
  const bool isSharing = isUsed || program_.used() != nullptr;
  if (isSharing != clipboardTimer_.isActive()) {
    isSharing ? clipboardTimer_.start() : clipboardTimer_.stop();
  }
}

bool Application::eventFilter(QObject* const watched, QEvent* const event) {
  if (event->type() == QEvent::Quit) {
    window_->setProperty("isQuitting", true);
  }
  if (event->type() == QEvent::ApplicationActivate && !window_->isVisible()) {
    window_->show(); // A click on the icon, for example in the Dock.
  }
  // Shortcuts, in whichever window. While another computer has the keyboard, that takes
  // care of them.
  if (event->type() == QEvent::KeyPress && !RemoteScreen::hasKeyboard() &&
      watched->isWindowType()) {
    const auto& pressed = *static_cast<QKeyEvent*>(event);
    if (const auto key = toKey(pressed)) {
      const auto& shortcuts = program_.preferences()->settings().shortcuts;
      const app::Shortcut shortcut{*key, toModifiers(pressed.modifiers())};
      if (const auto found = std::ranges::find(shortcuts, shortcut);
          found != shortcuts.end() && !pressed.isAutoRepeat() &&
          program_.act(static_cast<app::Action>(found - shortcuts.begin()))) {
        return true;
      }
    }
  }
  return QObject::eventFilter(watched, event);
}

} // namespace ui
