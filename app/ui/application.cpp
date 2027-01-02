#include "application.hpp"

#include "../here.hpp"
#include "../moving.hpp"
#include "../run.hpp"
#include "../started.hpp"
#include "../talks.hpp"
#include "keys.hpp"
#include "remote_screen.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileOpenEvent>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace ui {
Application::Application(Options options)
    : options_{std::move(options)}, program_{[this](auto task) { node_->tell(std::move(task)); }},
      requests_{options_.needs,
                [](const auto permission) {
                  if (permission != desktop::Permission::localNetwork) { // macOS asks by itself.
                    desktop::ask(permission);
                  }
                },
                [this](const std::string& line) { program_.say(QString::fromStdString(line)); }},
      updates_{[this] { return isQuiet_; }} {
  auto loaded = app::load(options_.folder / "settings");
  if (loaded.settings.name.empty()) {
    loaded.settings.name = app::computerName();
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

  connect(&updates_, &Updates::told, &program_, [this](const auto& what, const bool isProblem) {
    using Kind = view::Program::MessageKind;
    program_.say(what, isProblem ? Kind::Problem : Kind::Info);
  });
  if (options_.usesTailscale) {
    connect(&program_, &view::Program::lookAsked, &tailnet_, &view::Tailnet::look);
  }
  connect(&tailnet_, &view::Tailnet::found, &program_, &view::Program::setTailnet);
  desk_ = std::make_unique<app::Desk>(*node_, options_.screens);
  phones_ = std::make_unique<app::Phones>(*node_, options_.attached, options_.folder / "phones",
                                          options_.portOfOthers);
  connect(&program_, &view::Program::inviteAsked, this, &Application::invite);
  connect(&program_, &view::Program::logAsked, this, &Application::saveLog);
  inviteTimer_.setSingleShot(true);
  connect(&inviteTimer_, &QTimer::timeout, &program_, [this] {
    using Problem = net::RelayWire::Problem;
    const auto host =
        QUrl{QString::fromStdString(app::relay(program_.preferences()->settings().relay))}.host();
    const auto problem = node_->relayProblem();
    program_.say(
        problem == Problem::crowded
            ? tr("No invitation yet: too many computers in your network use %1, or they "
                 "connect too often. Try again in a minute.")
                  .arg(host)
        : problem == Problem::full
            ? tr("No invitation yet: %1 is full. Try again later, or set another relay.").arg(host)
            : tr("No invitation yet: %1 cannot be reached. Check your internet "
                 "connection, or the relay in the settings.")
                  .arg(host),
        view::Program::MessageKind::Problem);
  });
  connect(&tailnet_, &view::Tailnet::found, this, [this](const auto& computers) {
    std::vector<std::string> phones;
    for (const auto& each : computers) {
      if (each.isOwnPhone && each.isOnline) {
        phones.push_back(each.addresses.constLast().toStdString()); // The first may be a name.
      }
    }
    phones_->lookAt(std::move(phones));
  });
  connect(&phonesTimer_, &QTimer::timeout, this, [this] {
    if (options_.usesTailscale) {
      tailnet_.look();
    }
  });
  // It only asks a program on this computer, and a phone that left home is back in this time.
  constexpr std::chrono::seconds kLookForPhonesEvery{15};
  phonesTimer_.start(kLookForPhonesEvery);
  connect(&lookTimer_, &QTimer::timeout, this, &Application::look);
  look();

  // As other programs of the system draw it. What Qt does by itself is spaced too widely.
  QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
  engine_.setInitialProperties({{QStringLiteral("program"), QVariant::fromValue(&program_)},
                                {QStringLiteral("updates"), QVariant::fromValue(&updates_)}});
  engine_.loadFromModule("kapc.ui", "Main");
  if (engine_.rootObjects().isEmpty()) {
    throw std::runtime_error{"the window cannot be loaded"};
  }
  window_ = qobject_cast<QQuickWindow*>(engine_.rootObjects().constFirst());
  qGuiApp->installEventFilter(this);
}

Application::~Application() {
  qGuiApp->removeEventFilter(this);
  // Ends with an answer if Tailscale is still being asked, and nobody is left for that.
  tailnet_.disconnect();
  phones_.reset(); // It uses the node.
  node_.reset();   // It calls the rest of this.
}

// All of these come from the thread of the node, or from others.
app::Node::Parts Application::parts() {
  return {.onView =
              [this](app::View view) {
                QMetaObject::invokeMethod(this, [this, view = std::move(view)] {
                  desk_->set(view);
                  phones_->set(view);
                  needed_ = app::neededFor(view, false);
                  isQuiet_ = app::isQuiet(view);
                  program_.set(view);
                });
              },
          .onPicture =
              [this](const net::Key& key, video::Picture picture) {
                const std::scoped_lock lock{mutex_};
                const bool isFirst = pictures_.empty();
                pictures_.insert_or_assign(key, std::move(picture));
                if (isFirst) {
                  QMetaObject::invokeMethod(this, &Application::showPictures);
                }
              },
          .onCopied =
              [this](clipboard::Content content) {
                QMetaObject::invokeMethod(
                    this, [this, content = std::move(content)] { desk_->write(content); });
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
          .files = app::loadMoving(options_.folder / "files"),
          .onFiles = [folder = options_.folder /
                               "files"](const net::Key& key,
                                        const auto& files) { app::saveMoving(key, files, folder); },
          .isFirstTime = [started = std::make_shared<app::Started>(options_.folder / "commands")](
                             const auto& id) { return started->isFirstTime(id); },
          .portOfOthers = options_.portOfOthers,
          .session = options_.session,
          .callDevices = options_.callDevices};
}

void Application::invite() {
  constexpr std::chrono::seconds kPatience{10}; // The relay mostly answers in less than one.
  if (inviteTimer_.isActive()) {
    return;
  }
  inviteTimer_.start(kPatience);
  node_->inviteAnyone(session::kInvitationIsGoodFor, [this](session::Invitation invitation) {
    invitation.relay = app::relayForOthers(program_.preferences()->settings().relay);
    QMetaObject::invokeMethod(this, [this, text = session::toText(invitation)] {
      inviteTimer_.stop();
      QGuiApplication::clipboard()->setText(QString::fromStdString(text));
      program_.say(
          tr("The invitation is copied. Send it to one person. It works once, for an hour."));
    });
  });
}

void Application::saveLog() {
  const QDir folder{QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)};
  const auto time = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH.mm"));
  QFile file{folder.filePath(QStringLiteral("kapc log %1.txt").arg(time))};
  const auto text =
      app::report(options_.folder, QGuiApplication::applicationVersion().toStdString());
  if (!file.open(QIODevice::WriteOnly) || file.write(text.data(), std::ssize(text)) < 0) {
    program_.say(tr("The log cannot be written to %1.").arg(folder.path()),
                 view::Program::MessageKind::Problem);
    return;
  }
  program_.say(tr("The log is in your downloads. Send it to whoever helps you."));
  QDesktopServices::openUrl(QUrl::fromLocalFile(folder.path()));
}

void Application::showPictures() {
  std::map<net::Key, video::Picture> pictures;
  {
    const std::scoped_lock lock{mutex_};
    pictures = std::exchange(pictures_, {});
  }
  for (const auto& [key, picture] : pictures) {
    program_.show(key, picture);
  }
}

void Application::look() {
  requests_.look(needed_);
  phones_->look();
  // While this computer uses another one, the window gets the same keys.
  if (stopKey_.wasPressed() && program_.used() == nullptr) {
    program_.toggleInput();
  }
  // Whoever presses the key that stops everything should not have to wait for it.
  constexpr std::chrono::milliseconds kLookAtKeysEvery{250};
  lookTimer_.start(std::min(desk_->look(), kLookAtKeysEvery));
}

bool Application::eventFilter(QObject* const watched, QEvent* const event) {
  if (event->type() == QEvent::Quit) {
    window_->setProperty("isQuitting", true);
  }
  if (event->type() == QEvent::FileOpen) { // An invitation, as a link.
    program_.pair(static_cast<QFileOpenEvent*>(event)->url().toString());
    return true;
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
