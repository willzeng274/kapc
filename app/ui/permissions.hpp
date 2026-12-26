#pragma once

#include "../view/rows.hpp"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ui {

// What this computer still has to allow. Systems do not tell when that changes, so it
// looks from time to time while someone sees it.
class Permissions : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QAbstractItemModel* list READ list CONSTANT)
  Q_PROPERTY(bool startsAtLogin READ startsAtLogin WRITE setStartsAtLogin NOTIFY changed)

public:
  explicit Permissions(QObject* parent = nullptr);
  [[nodiscard]] QAbstractItemModel* list() { return &list_; }
  [[nodiscard]] bool startsAtLogin() const { return startsAtLogin_; }
  void setStartsAtLogin(bool on);

public slots:
  // Or shows where to take it back.
  void ask(int row);

signals:
  void changed();

private:
  struct Row {
    QString name;
    QString why;
    bool isAllowed{};
    bool operator==(const Row&) const = default;
  };
  void look();

  view::Rows<Row> list_;
  bool startsAtLogin_{};
  QTimer timer_;
};

} // namespace ui
