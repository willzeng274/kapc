#pragma once

#include "device.hpp"

#include <QObject>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace view {

// The settings, for QML. Works like Device.
class Preferences final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("There is one in the program.")

  Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
  Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY changed)
  Q_PROPERTY(int perSecond READ perSecond WRITE setPerSecond NOTIFY changed)
  Q_PROPERTY(int leastPerSecond READ leastPerSecond WRITE setLeastPerSecond NOTIFY changed)
  Q_PROPERTY(Prefer prefer READ prefer WRITE setPrefer NOTIFY changed)
  Q_PROPERTY(bool clipboard READ clipboard WRITE setClipboard NOTIFY changed)
  Q_PROPERTY(bool detailedJournal READ detailedJournal WRITE setDetailedJournal NOTIFY changed)
  Q_PROPERTY(QString relay READ relay WRITE setRelay NOTIFY changed)
  Q_PROPERTY(bool sound READ sound WRITE setSound NOTIFY changed)
  Q_PROPERTY(bool background READ background WRITE setBackground NOTIFY changed)
  Q_PROPERTY(bool fromAnywhere READ fromAnywhere WRITE setFromAnywhere NOTIFY changed)
  Q_PROPERTY(bool phones READ phones WRITE setPhones NOTIFY changed)
  Q_PROPERTY(bool virtualScreen READ virtualScreen WRITE setVirtualScreen NOTIFY changed)
  // One for each action.
  Q_PROPERTY(QStringList shortcuts READ shortcuts NOTIFY changed)

public:
  // The same as app::Action.
  enum class Action { Control, Pause, FullScreen, Talk, Stream, Show, End, Clipboard };
  Q_ENUM(Action)
  // The same as session::Prefer.
  enum class Prefer { Either = 1, Sharp, Fast };
  Q_ENUM(Prefer)

  Preferences(Tell tell, QObject* parent = nullptr);

  void set(const app::Settings& settings);
  [[nodiscard]] const app::Settings& settings() const { return settings_; }

  [[nodiscard]] QString name() const { return QString::fromStdString(settings_.name); }
  [[nodiscard]] int quality() const { return static_cast<int>(settings_.stream.quality); }
  [[nodiscard]] int perSecond() const { return settings_.stream.perSecond; }
  [[nodiscard]] int leastPerSecond() const { return settings_.stream.leastPerSecond; }
  [[nodiscard]] Prefer prefer() const { return static_cast<Prefer>(settings_.prefer); }
  [[nodiscard]] bool clipboard() const { return settings_.clipboard; }
  [[nodiscard]] bool detailedJournal() const { return settings_.detailedJournal; }
  [[nodiscard]] QString relay() const { return QString::fromStdString(settings_.relay); }
  [[nodiscard]] bool sound() const { return settings_.sound; }
  [[nodiscard]] bool background() const { return settings_.background; }
  [[nodiscard]] bool fromAnywhere() const { return settings_.fromAnywhere; }
  [[nodiscard]] bool phones() const { return settings_.phones; }
  [[nodiscard]] bool virtualScreen() const { return settings_.virtualScreen; }
  [[nodiscard]] QStringList shortcuts() const;

  void setName(const QString& name);
  void setQuality(int quality);
  void setPerSecond(int perSecond);
  void setLeastPerSecond(int leastPerSecond);
  void setPrefer(Prefer prefer);
  void setClipboard(bool on);
  void setDetailedJournal(bool on);
  void setRelay(const QString& relay);
  void setSound(bool on);
  void setBackground(bool on);
  void setFromAnywhere(bool on);
  void setPhones(bool on);
  void setVirtualScreen(bool on);

  // False if this action cannot have it.
  bool setShortcut(app::Action action, const app::Shortcut& shortcut);

public slots:
  void resetShortcuts();

signals:
  void changed();

private:
  void change(std::function<void(app::Settings&)> change);

  const Tell tell_;
  app::Settings settings_;
};

} // namespace view
