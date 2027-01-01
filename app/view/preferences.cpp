#include "preferences.hpp"

namespace view {

Preferences::Preferences(Tell tell, QObject* const parent)
    : QObject{parent}, tell_{std::move(tell)} {}

void Preferences::set(const app::Settings& settings) {
  if (settings != settings_) {
    settings_ = settings;
    emit changed();
  }
}

QStringList Preferences::shortcuts() const {
  QStringList result;
  for (const auto& shortcut : settings_.shortcuts) {
    result.append(QString::fromStdString(toText(shortcut)));
  }
  return result;
}

void Preferences::change(std::function<void(app::Settings&)> change) {
  tell_([change = std::move(change)](app::Node& node) { node.changeSettings(change); });
}

void Preferences::setName(const QString& name) {
  if (const auto text = name.trimmed().toStdString(); !text.empty()) {
    change([text](app::Settings& settings) { settings.name = text; });
  }
}
void Preferences::setQuality(const int quality) {
  change([quality](app::Settings& settings) {
    settings.stream.quality = static_cast<app::Quality>(quality);
  });
}
void Preferences::setPerSecond(const int perSecond) {
  change([perSecond](app::Settings& settings) { settings.stream.perSecond = perSecond; });
}
void Preferences::setLeastPerSecond(const int least) {
  change([least](app::Settings& settings) { settings.stream.leastPerSecond = least; });
}
void Preferences::setPrefer(const Prefer prefer) {
  change([prefer](app::Settings& settings) {
    settings.prefer = static_cast<session::Prefer>(prefer);
  });
}
void Preferences::setClipboard(const bool on) {
  change([on](app::Settings& settings) { settings.clipboard = on; });
}
void Preferences::setDetailedJournal(const bool on) {
  change([on](app::Settings& settings) { settings.detailedJournal = on; });
}
void Preferences::setRelay(const QString& relay) {
  change(
      [text = relay.trimmed().toStdString()](app::Settings& settings) { settings.relay = text; });
}
void Preferences::setSound(const bool on) {
  change([on](app::Settings& settings) { settings.sound = on; });
}
void Preferences::setBackground(const bool on) {
  change([on](app::Settings& settings) { settings.background = on; });
}
void Preferences::setFromAnywhere(const bool on) {
  change([on](app::Settings& settings) { settings.fromAnywhere = on; });
}
void Preferences::setPhones(const bool on) {
  change([on](app::Settings& settings) { settings.phones = on; });
}
void Preferences::setVirtualScreen(const bool on) {
  change([on](app::Settings& settings) { settings.virtualScreen = on; });
}

bool Preferences::setShortcut(const app::Action action, const app::Shortcut& shortcut) {
  if (!canUse(settings_.shortcuts, action, shortcut)) {
    return false;
  }
  change([action, shortcut](app::Settings& settings) {
    if (canUse(settings.shortcuts, action, shortcut)) {
      settings.shortcuts[static_cast<std::size_t>(action)] = shortcut;
    }
  });
  return true;
}
void Preferences::resetShortcuts() {
  change([](app::Settings& settings) { settings.shortcuts = app::defaultShortcuts(); });
}

} // namespace view
