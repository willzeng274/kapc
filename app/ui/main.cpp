#include "../here.hpp"
#include "../run.hpp"
#include "application.hpp"

#include <SDL3/SDL.h>
#include <journal/build.hpp>
#include <journal/journal.hpp>

#include <QGuiApplication>
#include <QMessageLogger>
#include <QProcess>
#include <QQuickStyle>
#include <QTimer>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <optional>
#include <string>

#ifdef Q_OS_WIN
#include <update.hpp>

#include <filesystem>

#include <windows.h>
#endif

namespace {

volatile std::sig_atomic_t isAskedToEnd = 0;
// A signal cannot wake Qt. Systems give a program some seconds to end.
constexpr std::chrono::milliseconds kLookEvery{250};
// Nobody sees that it started again after an update, if its window was closed before.
constexpr const char* kStaysHidden = "KAPC_STAYS_HIDDEN";

#ifdef Q_OS_WIN
// A version that was downloaded before. True if it is in place now, and this is the old one. If
// not, this one goes on, and problem says why.
bool applyUpdate(std::string& problem) {
  if (!std::filesystem::exists(app::folder() / "update")) {
    return false;
  }
  constexpr int kLongest = 120'000; // In milliseconds.
  QProcess kaplet;
  kaplet.setCreateProcessArgumentsModifier([](auto* const how) { how->flags |= CREATE_NO_WINDOW; });
  kaplet.start(QCoreApplication::applicationDirPath() + QStringLiteral("/kaplet"),
               {QStringLiteral("update"), kaplet::kApply});
  const bool isDone = kaplet.waitForFinished(kLongest);
  if (!isDone || kaplet.exitCode() == EXIT_FAILURE) {
    problem = isDone ? kaplet.readAllStandardError().trimmed().toStdString() : "it took too long";
  }
  return isDone && kaplet.exitCode() == kaplet::kUpdated;
}
#endif

} // namespace

int main(int count, char** arguments) {
#ifdef Q_OS_MACOS
  // Or it asks to be in front. macOS does that once the first window is shown, which can be the
  // small bar, hours later while someone writes in another program.
  qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
#endif
  QGuiApplication application{count, arguments};
  const auto own = QCoreApplication::applicationFilePath(); // Before anything takes its place.
  QGuiApplication::setApplicationName(QStringLiteral("kapc"));
  QGuiApplication::setApplicationVersion(
      QStringLiteral(KAPC_VERSION " (%1)").arg(QString::fromUtf8(journal::commit())));
  QGuiApplication::setQuitOnLastWindowClosed(false); // Others can still use this computer.
  std::string updateProblem;
#ifdef Q_OS_WIN
  if (applyUpdate(updateProblem)) {
    return QProcess::startDetached(own, QGuiApplication::arguments().mid(1)) ? EXIT_SUCCESS
                                                                             : EXIT_FAILURE;
  }
#endif
  QQuickStyle::setStyle(QStringLiteral("Basic"));
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // Or nothing but a kill ends this.
  SDL_SetHint(SDL_HINT_AUDIO_INCLUDE_MONITORS, "1");
  const bool audio = SDL_InitSubSystem(SDL_INIT_AUDIO);
  if (!audio) {
    qWarning("Audio unavailable: %s", SDL_GetError());
  }

  ui::Application::Options options{.folder = app::folder()};
  // A second folder and port give a second computer on the same one, for development:
  // kapc <folder> <port>
  if (const auto given = QGuiApplication::arguments(); given.size() == 3) {
    options.folder = given[1].toStdU16String();
    options.port = given[2].toUShort();
  }
  std::optional<app::Run> run{std::in_place, options.folder, "kapc", KAPC_VERSION};
  if (!updateProblem.empty()) {
    journal::write("update_failed", {{"what", updateProblem}});
  }
  int result = EXIT_SUCCESS;
  bool wasHidden = false;
  std::signal(SIGTERM, [](int) { isAskedToEnd = 1; }); // As installers and systems do.
  try {
    ui::Application program{std::move(options)};
#ifndef Q_OS_MACOS
    // On macOS, opening a program activates it, and that shows the window.
    if (!qEnvironmentVariableIsSet(kStaysHidden)) {
      program.window()->show();
    }
    qunsetenv(kStaysHidden);
#endif
    if (const auto given = QGuiApplication::arguments(); given.size() == 2) {
      program.program().pair(given[1]); // An invitation, where links are given like this.
    }
    QTimer askedToEnd;
    QObject::connect(&askedToEnd, &QTimer::timeout, [] {
      if (isAskedToEnd != 0) {
        QGuiApplication::exit();
      }
    });
    askedToEnd.start(kLookEvery);
    result = QGuiApplication::exec();
    wasHidden = !program.window()->isVisible();
  } catch (const std::exception& error) {
    std::cerr << "kapc cannot start: " << error.what() << '\n';
    result = EXIT_FAILURE;
  }
  run.reset();
  SDL_Quit();
  // The folder and the port, but not an invitation once more.
  const auto again = QGuiApplication::arguments().size() == 3 ? QGuiApplication::arguments().mid(1)
                                                              : QStringList{};
  if (result == ui::Updates::kStartAgain) { // As the new version, now that the port is free.
    if (wasHidden) {
      qputenv(kStaysHidden, "1");
    }
    result = QProcess::startDetached(own, again) ? EXIT_SUCCESS : EXIT_FAILURE;
  }
  // Some threads still wait for another program that hangs. A usual exit would take away what they
  // use, and they would crash.
  std::_Exit(result);
}
