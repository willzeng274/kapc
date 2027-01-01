#pragma once

#include "../questions.hpp"
#include "call.hpp"
#include "device.hpp"
#include "preferences.hpp"
#include "tailnet.hpp"

#include <QObject>
#include <QPointer>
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
  // All that Tailscale knows, each with a name and the addresses it has.
  Q_PROPERTY(QVariantList tailnet READ tailnet NOTIFY tailnetChanged)
  Q_PROPERTY(QAbstractItemModel* users READ users CONSTANT) // That use us now.
  Q_PROPERTY(view::Preferences* preferences READ preferences CONSTANT)
  Q_PROPERTY(view::Call* call READ call CONSTANT)
  // Nothing if there is none.
  Q_PROPERTY(view::Device* used READ used NOTIFY changed)       // By us.
  Q_PROPERTY(view::Device* asking READ asking NOTIFY changed)   // To use us.
  Q_PROPERTY(view::Device* pairing READ pairing NOTIFY changed) // With us.
  // Someone uses this computer, or it uses another one. Two at once would show each other.
  Q_PROPERTY(bool inSession READ isInSession NOTIFY changed)
  // Nobody can use this computer, until someone here says otherwise.
  // Whether anyone uses something here, also only a command or a port.
  Q_PROPERTY(bool isActive READ isActive NOTIFY changed)
  Q_PROPERTY(bool stopped READ isStopped WRITE setStopped NOTIFY changed)
  // Something to read for a moment, and the device to open for it, if any.
  Q_PROPERTY(QString message READ message NOTIFY messageChanged)
  // Before it, if it says what a shortcut does.
  Q_PROPERTY(QString messageKeys READ messageKeys NOTIFY messageChanged)
  Q_PROPERTY(MessageKind messageKind READ messageKind NOTIFY messageChanged)
  Q_PROPERTY(view::Device* messageFrom READ messageFrom NOTIFY messageChanged)

public:
  enum class MessageKind { Info, Problem, Talk, File };
  Q_ENUM(MessageKind)

  explicit Program(Tell tell, QObject* parent = nullptr);
  ~Program() override;

  void set(const app::View& view);
  void show(const net::Key& key, const video::Picture& picture);
  void tell(const app::Notice& notice);
  [[nodiscard]] bool isStopped() const { return isStopped_; }
  [[nodiscard]] bool isActive() const { return isActive_; }
  // Takes the mouse and the keyboard from everyone who uses this computer, or gives them back.
  // They still see the screen. False if there is nobody.
  bool toggleInput();
  void setStopped(bool on);
  void setTailnet(const std::vector<TailnetComputer>& computers);

  [[nodiscard]] QAbstractItemModel* devices() { return &devices_; }
  [[nodiscard]] QAbstractItemModel* nearby() { return &nearby_; }
  [[nodiscard]] QVariantList tailnet() const;
  [[nodiscard]] QAbstractItemModel* users() { return &users_; }
  [[nodiscard]] Preferences* preferences() { return &preferences_; }
  [[nodiscard]] Call* call() { return &call_; }
  [[nodiscard]] bool isInSession() const { return used_ != nullptr || isUsed_; }
  [[nodiscard]] Device* used() const { return used_; }
  [[nodiscard]] Device* asking() const { return asking_; }
  [[nodiscard]] Device* pairing() const { return pairing_; }
  [[nodiscard]] QString message() const { return message_; }
  [[nodiscard]] QString messageKeys() const { return messageKeys_; }
  [[nodiscard]] MessageKind messageKind() const { return messageKind_; }
  [[nodiscard]] Device* messageFrom() const { return messageFrom_; }

  // Why the window cannot close now. Empty if it can.
  Q_INVOKABLE [[nodiscard]] QString whyNotClose() const;
  // Does what a shortcut stands for. False if it means nothing now.
  bool act(app::Action action);

public slots:
  void say(const QString& message, view::Program::MessageKind kind = MessageKind::Info,
           view::Device* from = nullptr);
  // What the shortcut for an action does now, in a few words.
  void explain(app::Action action, const QString& what);
  void dismiss() { say({}); }
  void look(bool active = true);
  // An address, or an invitation.
  void pair(const QString& text);
  // Someone from anywhere, with a text that is copied then.
  void invite() { emit inviteAsked(); }
  // Into a file, for whoever helps with a problem.
  void saveLog() { emit logAsked(); }
  // To what asking asks for.
  void answer(bool allowed);
  void pairNearby(int row);

signals:
  void changed();
  void messageChanged();
  void tailnetChanged();
  // Shortcuts that only change what a window shows.
  void fullScreenAsked();
  void talkAsked();
  void streamAsked();
  void lookAsked();
  void inviteAsked();
  void logAsked();

private:
  struct Near {
    net::Key key{};  // Empty if only Tailscale knows it.
    QString address; // For Tailscale.
    QString name;
    bool operator==(const Near&) const = default;
  };
  void updateNearby();

  const Tell tell_;
  Preferences preferences_;
  Call call_;
  std::map<net::Key, Device*> all_;
  Rows<Device*> devices_;
  Rows<Device*> users_;
  Rows<Near> nearby_;
  std::vector<TailnetComputer> tailnet_;
  std::vector<Device*> strangers_; // On the local network.
  Device* used_{};
  bool isUsed_{};
  bool isStopped_{};
  bool isActive_{};
  app::Questions questions_;
  std::optional<app::Question> question_;
  Device* asking_{};
  Device* pairing_{};
  QString message_;
  QString messageKeys_;
  MessageKind messageKind_{};
  QPointer<Device> messageFrom_;
};

} // namespace view
