#pragma once

#include "device.hpp"
#include "rows.hpp"

#include <QObject>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

namespace view {

// The call that this computer is in, for QML. Works like Device.
class Call final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("There is one in the program.")

  Q_PROPERTY(bool isIn READ isIn NOTIFY changed)
  Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY changed)
  Q_PROPERTY(bool speaks READ speaks NOTIFY changed)
  // Who else is in it, each with a name, muted and speaks.
  Q_PROPERTY(QAbstractItemModel* others READ others CONSTANT)
  // Whom we rang, and who did not answer yet.
  Q_PROPERTY(QStringList calling READ calling NOTIFY changed)
  // Nothing if nobody rings.
  Q_PROPERTY(view::Device* ringing READ ringing NOTIFY changed)
  Q_PROPERTY(QStringList alreadyIn READ alreadyIn NOTIFY changed) // Besides that one.

public:
  explicit Call(Tell tell, QObject* parent = nullptr);

  void set(const session::CallView& view, const std::function<Device*(const net::Key&)>& find);

  [[nodiscard]] bool isIn() const { return view_.isIn; }
  [[nodiscard]] bool isMuted() const { return view_.isMuted; }
  [[nodiscard]] bool speaks() const { return view_.speaks; }
  [[nodiscard]] QAbstractItemModel* others() { return &others_; }
  [[nodiscard]] QStringList calling() const { return calling_; }
  [[nodiscard]] Device* ringing() const { return ringing_; }
  [[nodiscard]] QStringList alreadyIn() const;

  void setMuted(bool on);

  [[nodiscard]] bool isWith(const net::Key& key) const;
  [[nodiscard]] bool isCalling(const net::Key& key) const;

public slots:
  void ring(const view::Device* device);
  void answer(bool joins);
  void leave();
  // Someone else, for everyone.
  void muteOther(int row);

signals:
  void changed();

private:
  const Tell tell_;
  session::CallView view_;
  Rows<session::Speaker> others_;
  QStringList calling_;
  Device* ringing_{};
};

} // namespace view
