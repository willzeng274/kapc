#pragma once

#include "device.hpp"
#include "preferences.hpp"
#include "tailnet.hpp"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <map>
#include <vector>

namespace view {

// Everything that the windows show, and what can be done in them.
class Program final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("There is only one.")

  Q_PROPERTY(QAbstractItemModel* devices READ devices CONSTANT) // That are paired.
  Q_PROPERTY(QAbstractItemModel* nearby READ nearby CONSTANT)   // That are not.
  Q_PROPERTY(QAbstractItemModel* users READ users CONSTANT)     // That use us now.
  Q_PROPERTY(view::Preferences* preferences READ preferences CONSTANT)
  // Nothing if there is none.
  Q_PROPERTY(view::Device* used READ used NOTIFY changed)       // By us.
  Q_PROPERTY(view::Device* asking READ asking NOTIFY changed)   // To use us.
  Q_PROPERTY(view::Device* pairing READ pairing NOTIFY changed) // With us.
  // Something to read for a moment.
  Q_PROPERTY(QString message READ message NOTIFY messageChanged)

public:
  explicit Program(Tell tell, QObject* parent = nullptr);
  ~Program() override;

  void set(const app::View& view);
  void tell(const app::Notice& notice);
  void setTailnet(const std::vector<TailnetComputer>& computers);

  [[nodiscard]] QAbstractItemModel* devices() { return &devices_; }
  [[nodiscard]] QAbstractItemModel* nearby() { return &nearby_; }
  [[nodiscard]] QAbstractItemModel* users() { return &users_; }
  [[nodiscard]] Preferences* preferences() { return &preferences_; }
  [[nodiscard]] Device* used() const { return used_; }
  [[nodiscard]] Device* asking() const { return asking_; }
  [[nodiscard]] Device* pairing() const { return pairing_; }
  [[nodiscard]] QString message() const { return message_; }

  void say(const QString& message);
  // Why the window cannot close now. Empty if it can.
  [[nodiscard]] QString whyNotClose() const;
  // Does what a shortcut stands for. False if it means nothing now.
  bool act(app::Action action);

public slots:
  void look(); // For computers that are nearby.
  void pair(const QString& address);
  void pairNearby(int row);

signals:
  void changed();
  void messageChanged();
  // Shortcuts that only change what a window shows.
  void fullScreenAsked();
  void talkAsked();
  void streamAsked();
  void lookAsked();

private:
  struct Near {
    net::Key key{}; // Empty if only Tailscale knows it.
    QString name;
    QString address;
    bool inTailnet{};
    bool isOnline{true};
    bool operator==(const Near&) const = default;
  };
  void updateNearby();

  const Tell tell_;
  Preferences preferences_;
  std::map<net::Key, Device*> all_;
  Rows<Device*> devices_;
  Rows<Device*> users_;
  Rows<Near> nearby_;
  std::vector<TailnetComputer> tailnet_;
  std::vector<Device*> strangers_; // That are nearby.
  Device* used_{};
  Device* asking_{};
  Device* pairing_{};
  QString message_;
  QTimer messageTimer_;
};

} // namespace view
