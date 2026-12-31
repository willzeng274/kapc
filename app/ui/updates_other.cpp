#include "updates.hpp"

#include <journal/journal.hpp>
#include <update.hpp>

#include <QCoreApplication>
#include <QProcess>
#include <QSettings>
#include <QTimer>

#include <chrono>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// kaplet comes with kapc there, and gets newer versions of both.
namespace ui {
namespace {

using namespace std::chrono_literals;

constexpr auto kFirstLook = 1min; // Once everything else has started.
// The question is small, and nobody waits for the answer.
constexpr auto kLookEvery = 1h;
// Someone may be using this computer, so it waits for them.
constexpr auto kTryAgainAfter = 1min;

const QString kAutomatic = QStringLiteral("updates/automatic");

} // namespace

struct Updates::Native {
  QProcess kaplet;
  QSettings settings{QStringLiteral("kapc"), QStringLiteral("kapc")};
  QTimer look;
  bool isAsked{};
};

Updates::Updates(IsIdle isIdle, QObject* const parent)
    : QObject{parent}, native_{std::make_unique<Native>()}, isIdle_{std::move(isIdle)} {
  auto& kaplet = native_->kaplet;
#ifdef Q_OS_WIN
  kaplet.setCreateProcessArgumentsModifier([](auto* const how) { how->flags |= CREATE_NO_WINDOW; });
#endif
  kaplet.setProcessChannelMode(QProcess::MergedChannels);
  connect(&kaplet, &QProcess::finished, this, [this, &kaplet] {
    // Its last line says how it went.
    const auto line = QString::fromUtf8(kaplet.readAll()).trimmed().split(u'\n').last();
    const bool isUpdated =
        kaplet.exitStatus() == QProcess::NormalExit && kaplet.exitCode() == kaplet::kUpdated;
    const bool isProblem =
        !isUpdated && (kaplet.exitStatus() != QProcess::NormalExit || kaplet.exitCode() != 0);
    journal::write("looked_for_update", {{"new", isUpdated}, {"failed", isProblem}});
    if (isUpdated) {
      setReady([] { QCoreApplication::exit(kStartAgain); }); // It is put in place at the start.
    }
    if (native_->isAsked) {
      emit told(isUpdated ? tr("A new version is ready. Restart kapc to use it.") : line,
                isProblem);
    }
  });
  connect(&kaplet, &QProcess::errorOccurred, this, [this](const auto error) {
    if (error == QProcess::FailedToStart && native_->isAsked) {
      emit told(tr("kaplet is missing, which gets new versions."), true);
    }
  });
  connect(&native_->look, &QTimer::timeout, this, [this] {
    if (kaplet::wasReplaced()) { // By the system. It only has to start again.
      native_->look.stop();
      return setReady([] { QCoreApplication::exit(kStartAgain); });
    }
    const bool isFree = isIdle_();
    if (canBeAutomatic()) {
      native_->look.start(isFree ? std::chrono::milliseconds{kLookEvery} : kTryAgainAfter);
    }
    if (isFree && isAutomatic()) {
      native_->isAsked = false;
      start();
    }
  });
  native_->look.start(kFirstLook);
}
Updates::~Updates() = default;

bool Updates::canBeAutomatic() const {
#ifdef Q_OS_WIN
  return true;
#else
  return false;
#endif
}
bool Updates::isAutomatic() const {
  return canBeAutomatic() && native_->settings.value(kAutomatic, true).toBool();
}
void Updates::setAutomatic(const bool on) {
  native_->settings.setValue(kAutomatic, on);
  emit changed();
}
void Updates::look() {
  native_->isAsked = true;
  start();
}
void Updates::start() {
  if (native_->kaplet.state() == QProcess::NotRunning && !isReady()) {
    native_->kaplet.start(QCoreApplication::applicationDirPath() + QStringLiteral("/kaplet"),
#ifdef Q_OS_WIN
                          { QStringLiteral("update"), kaplet::kPrepare }
#else
                          {QStringLiteral("update")} // The system puts it in place at once.
#endif
    );
  }
}

} // namespace ui
