#include "../here.hpp"
#include "../run.hpp"
#include "application.hpp"

#include <SDL3/SDL.h>
#include <journal/build.hpp>

#include <QGuiApplication>
#include <QMessageLogger>
#include <QQuickStyle>
#include <QTimer>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <optional>

namespace {

volatile std::sig_atomic_t isAskedToEnd = 0;
constexpr std::chrono::milliseconds kLookEvery{250};

} // namespace

int main(int count, char** arguments) {
#ifdef Q_OS_MACOS
  // Or it asks to be in front. macOS does that once the first window is shown, which can be the
  // small bar, hours later while someone writes in another program.
  qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
#endif
  QGuiApplication application{count, arguments};
  QGuiApplication::setApplicationName(QStringLiteral("kapc"));
  QGuiApplication::setApplicationVersion(
      QStringLiteral(KAPC_VERSION " (%1)").arg(QString::fromUtf8(journal::commit())));
  QGuiApplication::setQuitOnLastWindowClosed(false); // Others can still use this computer.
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
  int result = EXIT_SUCCESS;
  std::signal(SIGTERM, [](int) { isAskedToEnd = 1; }); // As installers and systems do.
  try {
    ui::Application program{std::move(options)};
#ifndef Q_OS_MACOS
    // On macOS, opening a program activates it, and that shows the window.
    program.window()->show();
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
  } catch (const std::exception& error) {
    std::cerr << "kapc cannot start: " << error.what() << '\n';
    result = EXIT_FAILURE;
  }
  run.reset();
  SDL_Quit();
  // Some threads still wait for another program that hangs. A usual exit would take away what they
  // use, and they would crash.
  std::_Exit(result);
}
