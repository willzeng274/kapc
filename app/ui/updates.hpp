#pragma once

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>

namespace ui {

// Newer versions of kapc. On macOS they are looked for once a day, and put in place while nobody
// uses this computer or the window. Elsewhere when someone asks for it.
class Updates : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("There is only one.")
  // On macOS, only a version that was made for others looks for newer ones.
  Q_PROPERTY(bool works READ works CONSTANT)
  Q_PROPERTY(bool canBeAutomatic READ canBeAutomatic CONSTANT)
  Q_PROPERTY(bool automatic READ isAutomatic WRITE setAutomatic NOTIFY changed)

public:
  // Whether kapc can start again now without disturbing anyone.
  using IsIdle = std::function<bool()>;
  explicit Updates(IsIdle isIdle, QObject* parent = nullptr);
  ~Updates() override;

  [[nodiscard]] bool works() const { return native_ != nullptr; }
  [[nodiscard]] bool canBeAutomatic() const;
  [[nodiscard]] bool isAutomatic() const;
  void setAutomatic(bool on);

public slots:
  // Shows what it finds, or tells it.
  void look();

signals:
  void changed();
  void told(const QString& what, bool isProblem);

private:
  // Restarts kapc with the new version, as soon as that disturbs nobody.
  void install(std::function<void()> restart);

  struct Native;
  std::unique_ptr<Native> native_;
  const IsIdle isIdle_;
  std::function<void()> restart_;
  QTimer timer_;
};

} // namespace ui
