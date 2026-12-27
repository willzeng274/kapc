#include "events.hpp"

#include <QEventLoop>
#include <QGuiApplication>
#include <QTimer>

#include <string>

namespace kaplet {

// Only the clipboard needs it here.
struct Events::State {
  std::string name{"kaplet"};
  char* arguments[2]{name.data(), nullptr};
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
