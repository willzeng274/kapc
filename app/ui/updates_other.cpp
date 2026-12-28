#include "updates.hpp"

#include <QCoreApplication>
#include <QProcess>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// kaplet comes with kapc there, and can get newer versions of both.
namespace ui {

struct Updates::Native {
  QProcess kaplet;
};

Updates::Updates(IsIdle isIdle, QObject* const parent)
    : QObject{parent}, native_{std::make_unique<Native>()}, isIdle_{std::move(isIdle)} {
  auto& kaplet = native_->kaplet;
#ifdef Q_OS_WIN
  kaplet.setCreateProcessArgumentsModifier([](auto* const how) { how->flags |= CREATE_NO_WINDOW; });
#endif
  kaplet.setProcessChannelMode(QProcess::MergedChannels);
  const auto tell = [this, &kaplet] {
    // Its last line says how it went.
    const auto lines = QString::fromUtf8(kaplet.readAll()).trimmed().split(u'\n');
    emit told(lines.last(), kaplet.exitStatus() != QProcess::NormalExit || kaplet.exitCode() != 0);
  };
  connect(&kaplet, &QProcess::finished, this, tell);
  connect(&kaplet, &QProcess::errorOccurred, this, [this](const auto error) {
    if (error == QProcess::FailedToStart) {
      emit told(tr("kaplet is missing, which gets new versions."), true);
    }
  });
}
Updates::~Updates() = default;

bool Updates::canBeAutomatic() const {
  return false;
}
bool Updates::isAutomatic() const {
  return false;
}
void Updates::setAutomatic(bool /*on*/) {}
void Updates::look() {
  if (native_->kaplet.state() == QProcess::NotRunning) {
    native_->kaplet.start(QCoreApplication::applicationDirPath() + QStringLiteral("/kaplet"),
                          {QStringLiteral("update")});
  }
}

} // namespace ui
