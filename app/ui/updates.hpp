#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>

namespace ui {

// Newer versions of kapc. They are looked for and downloaded by themselves, but only start when
// someone wants that, or with the next start of kapc. On Linux the service that comes with the
// package gets them.
class Updates : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("There is only one.")
  // On macOS, only a version that was made for others looks for newer ones.
  Q_PROPERTY(bool works READ works CONSTANT)
  Q_PROPERTY(bool canBeAutomatic READ canBeAutomatic CONSTANT)
  // A new version is there, and only has to be started.
  Q_PROPERTY(bool ready READ isReady NOTIFY changed)
  Q_PROPERTY(bool automatic READ isAutomatic WRITE setAutomatic NOTIFY changed)

public:
  // Whether a download now would disturb nobody.
  using IsIdle = std::function<bool()>;
  // What the program ends with to be started again.
  static constexpr int kStartAgain = 77;
  explicit Updates(IsIdle isIdle, QObject* parent = nullptr);
  ~Updates() override;

  [[nodiscard]] bool works() const { return native_ != nullptr; }
  [[nodiscard]] bool canBeAutomatic() const;
  [[nodiscard]] bool isReady() const { return restart_ != nullptr; }
  [[nodiscard]] bool isAutomatic() const;
  void setAutomatic(bool on);

public slots:
  // Shows what it finds, or tells it.
  void look();
  void restart();

signals:
  void changed();
  void told(const QString& what, bool isProblem);

private:
  void start(); // Not on macOS.
  // Once a new version is there. Calls it when someone wants to start it.
  void setReady(std::function<void()> restart);

  struct Native;
  std::unique_ptr<Native> native_;
  const IsIdle isIdle_;
  std::function<void()> restart_;
};

} // namespace ui
