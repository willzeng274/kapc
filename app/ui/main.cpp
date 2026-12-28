#include "../here.hpp"
#include "../run.hpp"
#include "application.hpp"

#include <SDL3/SDL.h>
#include <journal/build.hpp>

#include <QGuiApplication>
#include <QMessageLogger>
#include <QQuickStyle>
#include <QScopeGuard>

#include <cstdlib>
#include <exception>
#include <iostream>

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
  const auto shutdown = qScopeGuard([] { SDL_Quit(); });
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
  const app::Run run{options.folder, "kapc", KAPC_VERSION};
  try {
    ui::Application program{std::move(options)};
#ifndef Q_OS_MACOS
    // On macOS, opening a program activates it, and that shows the window.
    program.window()->show();
#endif
    if (const auto given = QGuiApplication::arguments(); given.size() == 2) {
      program.program().pair(given[1]); // An invitation, where links are given like this.
    }
    return QGuiApplication::exec();
  } catch (const std::exception& error) {
    std::cerr << "kapc cannot start: " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
