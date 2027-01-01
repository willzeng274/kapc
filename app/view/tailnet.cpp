#include "tailnet.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>

namespace view {
namespace {

QString findTailscale() {
  const auto name = QStringLiteral("tailscale");
  if (const auto path = QStandardPaths::findExecutable(name); !path.isEmpty()) {
    return path;
  }
  // Programs that are not started from a terminal do not look there.
  if (const auto path = QStandardPaths::findExecutable(
          name, {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin")});
      !path.isEmpty()) {
    return path;
  }
  return QStandardPaths::findExecutable(
      QStringLiteral("Tailscale"), {QStringLiteral("/Applications/Tailscale.app/Contents/MacOS")});
}

} // namespace

std::vector<TailnetComputer> readTailnet(const QByteArray& status) {
  std::vector<TailnetComputer> computers;
  const auto all = QJsonDocument::fromJson(status).object();
  const auto ownerOf = [](const QJsonObject& each) {
    return each.value(QStringLiteral("UserID")).toInteger();
  };
  const auto us = ownerOf(all.value(QStringLiteral("Self")).toObject());
  const auto peers = all.value(QStringLiteral("Peer"));
  for (const auto& value : peers.toObject()) {
    const auto peer = value.toObject();
    auto addresses = peer.value(QStringLiteral("TailscaleIPs")).toVariant().toStringList();
    auto host = peer.value(QStringLiteral("DNSName")).toString();
    if (host.endsWith(QLatin1Char('.'))) {
      host.chop(1);
    }
    if (addresses.isEmpty()) {
      continue;
    }
    // Phones have a name for people, and the one for the network is good for all.
    const auto name = host.isEmpty() ? peer.value(QStringLiteral("HostName")).toString()
                                     : host.section(QLatin1Char('.'), 0, 0);
    if (!host.isEmpty()) {
      addresses.prepend(host);
    }
    computers.push_back(
        {.name = name,
         .addresses = addresses,
         .isOnline = peer.value(QStringLiteral("Online")).toBool(),
         .isOwnPhone = us != 0 && ownerOf(peer) == us &&
                       peer.value(QStringLiteral("OS")).toString() == QLatin1String("iOS")});
  }
  std::ranges::sort(computers, {},
                    [](const auto& each) { return std::pair{!each.isOnline, each.name}; });
  return computers;
}

Tailnet::Tailnet(QObject* const parent) : QObject{parent} {
  connect(&process_, &QProcess::finished, this,
          [this] { emit found(readTailnet(process_.readAllStandardOutput())); });
}

void Tailnet::look() {
  const auto program = findTailscale();
  if (!program.isEmpty() && process_.state() == QProcess::NotRunning) {
    process_.start(program, {QStringLiteral("status"), QStringLiteral("--json")});
  }
}

} // namespace view
