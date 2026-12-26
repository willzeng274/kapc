#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>

#include <vector>

namespace view {

struct TailnetComputer {
  QString name;
  QString address;
  QString host; // The name for the network.
  bool isOnline{};
  bool operator==(const TailnetComputer&) const = default;
};

// From what `tailscale status --json` prints. Without this computer.
[[nodiscard]] std::vector<TailnetComputer> readTailnet(const QByteArray& status);

// Asks the Tailscale on this computer, if there is one.
class Tailnet final : public QObject {
  Q_OBJECT
public:
  explicit Tailnet(QObject* parent = nullptr);
  void look();

signals:
  void found(const std::vector<view::TailnetComputer>& computers);

private:
  QProcess process_;
};

} // namespace view
