#include "events.hpp"

#include <QEventLoop>
#include <QGuiApplication>
#include <QTimer>

#include <string>

namespace kaplet {
namespace {

// A server has no desktop, and Qt ends the program when it finds none.
char* withoutDesktop(char* const name) {
#ifdef __linux__
  if (!qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY") &&
      !qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
#endif
  return name;
}

} // namespace

// Only the clipboard needs it here.
struct Events::State {
  std::string name{"kaplet"};
  char* arguments[2]{withoutDesktop(name.data()), nullptr};
  int count{1};
  QGuiApplication application{count, arguments};
};

Events::Events() : state_{std::make_unique<State>()} {}
Events::~Events() = default;

void Events::handle(const std::chrono::milliseconds time) {
  QEventLoop loop;
  QTimer::singleShot(time, &loop, &QEventLoop::quit);
  loop.exec();
}

} // namespace kaplet
