#pragma once

#include "../view/rows.hpp"

#include <desktop/permission.hpp>

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <optional>

namespace ui {

// What this computer still has to allow. Systems do not tell when that changes, so it
// looks from time to time while someone sees it.
class Permissions : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QAbstractItemModel* list READ list CONSTANT)
  Q_PROPERTY(bool startsAtLogin READ startsAtLogin WRITE setStartsAtLogin NOTIFY changed)
  Q_PROPERTY(bool reachesNetwork READ reachesNetwork NOTIFY changed)

public:
  explicit Permissions(QObject* parent = nullptr);
  [[nodiscard]] QAbstractItemModel* list() { return &list_; }
  [[nodiscard]] bool startsAtLogin() const { return startsAtLogin_; }
  void setStartsAtLogin(bool on);
  // False if the system blocks the local network, so that every device seems to be away.
  [[nodiscard]] bool reachesNetwork() const { return reachesNetwork_; }

public slots:
  // Or shows where to take it back.
  void ask(int row);
  void openNetworkSettings();

signals:
  void changed();

private:
  struct Row {
    QString name;
    QString why;
    bool isAllowed{};
    std::optional<desktop::Permission> permission{}; // Nothing for the microphone device.
    bool operator==(const Row&) const = default;
  };
  void look();

  view::Rows<Row> list_;
  bool startsAtLogin_{};
  int refused_{}; // How often in a row.
  bool reachesNetwork_{true};
  QTimer timer_;
};

} // namespace ui
