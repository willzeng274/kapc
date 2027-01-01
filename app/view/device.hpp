#pragma once

#include "../node.hpp"
#include "rows.hpp"

#include <QObject>
#include <QPoint>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>

namespace view {

// Calls something on the node, soon.
using Tell = std::function<void(std::function<void(app::Node&)>)>;

// Another computer, for QML. All of it is what the node said last. Setting a property
// only asks the node, and the property changes when the node did.
class Device final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("They come from the program.")

  Q_PROPERTY(Kind kind READ kind NOTIFY changed)
  Q_PROPERTY(QString iconName READ iconName NOTIFY changed)
  Q_PROPERTY(bool onlyUses READ onlyUses NOTIFY changed)
  Q_PROPERTY(QString id READ id CONSTANT)
  Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed)
  Q_PROPERTY(bool known READ isKnown NOTIFY changed)
  Q_PROPERTY(bool online READ isOnline NOTIFY changed)
  // How it is reached now, for people.
  Q_PROPERTY(QString connection READ connection NOTIFY changed)
  Q_PROPERTY(Route route READ route WRITE setRoute NOTIFY changed)
  // The newest name or IPv4 address on the local network, and all in Tailscale.
  Q_PROPERTY(QString localAddress READ localAddress NOTIFY changed)
  Q_PROPERTY(QStringList tailnetAddresses READ tailnetAddresses NOTIFY changed)
  Q_PROPERTY(Pairing pairing READ pairing NOTIFY changed)
  Q_PROPERTY(QString code READ code NOTIFY changed)

  // While we use it.
  Q_PROPERTY(State state READ state NOTIFY changed)
  Q_PROPERTY(bool paused READ isPaused WRITE setPaused NOTIFY changed)
  Q_PROPERTY(bool controls READ controls WRITE setControls NOTIFY changed)
  Q_PROPERTY(bool mayControl READ mayControl NOTIFY changed)
  Q_PROPERTY(bool inCall READ isInCall NOTIFY changed) // With us.
  Q_PROPERTY(bool isRung READ isRung NOTIFY changed)   // By us, without an answer yet.
  Q_PROPERTY(bool hasMouse READ hasMouse NOTIFY changed)
  Q_PROPERTY(bool hasKeys READ hasKeys NOTIFY changed)
  // Our mouse stays where it is and only says how far it moves, as games want it.
  // Whether the mouse and the keyboard of this computer work there right now.
  Q_PROPERTY(bool isDriven READ isDriven NOTIFY changed)
  Q_PROPERTY(bool holdsMouse READ holdsMouse WRITE setHoldsMouse NOTIFY changed)
  Q_PROPERTY(bool canHoldMouse READ canHoldMouse NOTIFY changed)
  // Why there is no picture. Empty if there is one, or soon.
  Q_PROPERTY(QString whyDark READ whyDark NOTIFY changed)
  // Why it does not feel like a computer that is here. Empty if it does.
  Q_PROPERTY(QString trouble READ trouble NOTIFY changed)
  Q_PROPERTY(bool clipboard READ clipboard WRITE setClipboard NOTIFY changed)
  Q_PROPERTY(bool listens READ listens WRITE setListens NOTIFY changed)
  Q_PROPERTY(bool speaks READ speaks WRITE setSpeaks NOTIFY changed)
  Q_PROPERTY(QStringList screens READ screens NOTIFY changed)
  Q_PROPERTY(int screen READ screen WRITE setScreen NOTIFY changed)
  Q_PROPERTY(QVariantMap statistics READ statistics NOTIFY changed)
  // A program that uses it at the same time, and in which app. Empty if none does.
  Q_PROPERTY(QString whoWorks READ whoWorks NOTIFY changed)
  Q_PROPERTY(bool whoWaits READ whoWaits NOTIFY changed)

  // While it uses us.
  // What it asks for, and nobody answered yet.
  Q_PROPERTY(Question question READ question NOTIFY changed)
  Q_PROPERTY(bool usesUs READ usesUs NOTIFY changed)
  Q_PROPERTY(bool watchesUs READ watchesUs NOTIFY changed)
  Q_PROPERTY(bool controlsUs READ controlsUs NOTIFY changed)
  // The mouse and the keyboard here, for whoever sits here.
  Q_PROPERTY(bool keepsInput READ keepsInput WRITE setKeepsInput NOTIFY changed)
  // If it is a program: the app and the window that it is in now, and where on the desktop. The app
  // is empty while it uses the mouse here. Nothing of it means anything unless isWorking.
  Q_PROPERTY(bool isWorking READ isWorking NOTIFY changed)
  Q_PROPERTY(QString workingApp READ workingApp NOTIFY changed)
  Q_PROPERTY(int workingWindow READ workingWindow NOTIFY changed)
  Q_PROPERTY(QPoint workingAt READ workingAt NOTIFY changed)
  // It waits, because a person has what it was using.
  Q_PROPERTY(bool yields READ yields NOTIFY changed)
  Q_PROPERTY(bool heldBack READ isHeldBack WRITE setHeldBack NOTIFY changed)
  Q_PROPERTY(bool pausedItself READ pausedItself NOTIFY changed)

  // What is set for it.
  Q_PROPERTY(bool withoutAsking READ withoutAsking WRITE setWithoutAsking NOTIFY changed)
  Q_PROPERTY(bool maySeeScreen READ maySeeScreen WRITE setMaySeeScreen NOTIFY changed)
  Q_PROPERTY(bool mayUseMouse READ mayUseMouse WRITE setMayUseMouse NOTIFY changed)
  Q_PROPERTY(bool mayUseKeys READ mayUseKeys WRITE setMayUseKeys NOTIFY changed)
  Q_PROPERTY(bool mayUseClipboard READ mayUseClipboard WRITE setMayUseClipboard NOTIFY changed)
  Q_PROPERTY(bool mayShare READ mayShare WRITE setMayShare NOTIFY changed)
  Q_PROPERTY(bool mayRunCommands READ mayRunCommands WRITE setMayRunCommands NOTIFY changed)
  Q_PROPERTY(QString wantedCommand READ wantedCommand NOTIFY changed)
  Q_PROPERTY(int wantedPort READ wantedPort NOTIFY changed)
  Q_PROPERTY(QString wantedPortFor READ wantedPortFor NOTIFY changed)
  Q_PROPERTY(QList<int> ports READ ports NOTIFY changed) // Here, that may lead there.
  Q_PROPERTY(QList<int> openPorts READ openPorts NOTIFY changed)
  Q_PROPERTY(bool staysAwake READ staysAwake WRITE setStaysAwake NOTIFY changed)
  // These are 0 for what is in the settings.
  Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY changed)
  Q_PROPERTY(int perSecond READ perSecond WRITE setPerSecond NOTIFY changed)
  Q_PROPERTY(int leastPerSecond READ leastPerSecond WRITE setLeastPerSecond NOTIFY changed)
  // With what is in the settings filled in.
  Q_PROPERTY(int shownQuality READ shownQuality NOTIFY changed)
  Q_PROPERTY(int shownPerSecond READ shownPerSecond NOTIFY changed)
  Q_PROPERTY(int shownLeastPerSecond READ shownLeastPerSecond NOTIFY changed)

  Q_PROPERTY(QAbstractItemModel* talk READ talk CONSTANT)
  Q_PROPERTY(QAbstractItemModel* files READ files CONSTANT)

public:
  // Where we are with using it. Always exactly one of these.
  enum class State {
    Unused,
    Connecting, // For the first time, or again after a lost connection.
    Asking,     // Someone has to allow it there.
    Starting,   // Allowed, but there is nothing to see yet.
    Shown,
    Paused,   // By us.
    HeldBack, // Paused by someone there.
    Stopped,
  };
  Q_ENUM(State)

  // In the order of app::Kind.
  enum class Kind { Computer, Phone, Agent, Remote };
  Q_ENUM(Kind)

  // In the order of app::Route.
  enum class Route { Automatic = 1, Local, Tailscale };
  Q_ENUM(Route)

  enum class Pairing { None, Calling, TypeCode, ShowCode, Waiting };
  Q_ENUM(Pairing)

  enum class Question { Nothing, Use, Screen, Input, Share, Shell, Port };
  Q_ENUM(Question)

  enum class File { Offered, Moving, Waiting, Done, Declined, Cancelled, Failed };
  Q_ENUM(File)

  Device(Tell tell, const net::Key& key, QObject* parent = nullptr);

  void set(const app::Computer& computer, const app::Settings& settings);
  [[nodiscard]] const app::Computer& computer() const { return computer_; }
  [[nodiscard]] const net::Key& key() const { return key_; }

  [[nodiscard]] QString id() const;
  [[nodiscard]] QString name() const { return QString::fromStdString(computer_.name); }
  [[nodiscard]] Kind kind() const { return static_cast<Kind>(computer_.kind); }
  // It has no screen that could be used from here.
  [[nodiscard]] QString iconName() const;
  [[nodiscard]] bool onlyUses() const { return kind() == Kind::Agent || kind() == Kind::Remote; }
  [[nodiscard]] bool isKnown() const { return computer_.known; }
  [[nodiscard]] bool isOnline() const { return computer_.stage == app::Stage::connected; }
  [[nodiscard]] QString connection() const;
  [[nodiscard]] Route route() const { return static_cast<Route>(known_.route); }
  [[nodiscard]] QString localAddress() const;
  [[nodiscard]] QStringList tailnetAddresses() const;
  [[nodiscard]] Pairing pairing() const;
  [[nodiscard]] QString code() const { return QString::fromStdString(computer_.code); }

  [[nodiscard]] State state() const;
  [[nodiscard]] bool isPaused() const { return computer_.use && computer_.use->paused; }
  [[nodiscard]] bool controls() const { return computer_.use && computer_.use->control; }
  [[nodiscard]] bool mayControl() const { return computer_.mayControl.value_or(true); }
  [[nodiscard]] bool hasMouse() const { return computer_.mayUseMouse; }
  [[nodiscard]] bool hasKeys() const { return computer_.mayUseKeys; }
  [[nodiscard]] bool clipboard() const { return computer_.use && computer_.use->clipboard; }
  [[nodiscard]] bool listens() const { return computer_.use && computer_.use->listen; }
  [[nodiscard]] bool speaks() const { return computer_.use && computer_.use->speak; }
  [[nodiscard]] QStringList screens() const;
  [[nodiscard]] int screen() const;
  [[nodiscard]] QString whyDark() const;
  [[nodiscard]] QString trouble() const;
  [[nodiscard]] QVariantMap statistics() const;

  [[nodiscard]] Question question() const { return question_; }
  void setQuestion(Question question);
  void setCall(bool isIn, bool isRung);
  [[nodiscard]] bool isDriven() const { return isDriven_; }
  void setDriven(bool on);
  // Takes the mouse and the keyboard there, or gives both back.
  Q_INVOKABLE void drive(bool on);
  // On a phone: the home screen, and everything that is open.
  Q_INVOKABLE void goHome();
  Q_INVOKABLE void showApps();
  [[nodiscard]] bool holdsMouse() const { return holdsMouse_; }
  void setHoldsMouse(bool on);
  [[nodiscard]] bool canHoldMouse() const;
  [[nodiscard]] bool isInCall() const { return isInCall_; }
  [[nodiscard]] bool isRung() const { return isRung_; }
  [[nodiscard]] bool usesUs() const { return computer_.theirs == session::Access::allowed; }
  [[nodiscard]] bool watchesUs() const { return computer_.watchesUs; }
  [[nodiscard]] bool controlsUs() const { return computer_.controlsUs; }
  [[nodiscard]] bool keepsInput() const { return computer_.keepsInput; }
  void setKeepsInput(bool on);
  // It uses something here, with or without the screen.
  [[nodiscard]] bool isActive() const {
    return usesUs() || !computer_.commands.empty() || !computer_.openPorts.empty();
  }
  [[nodiscard]] bool isWorking() const { return computer_.working.has_value(); }
  [[nodiscard]] QString workingApp() const;
  [[nodiscard]] int workingWindow() const;
  [[nodiscard]] QPoint workingAt() const;
  [[nodiscard]] bool yields() const { return computer_.yields; }
  [[nodiscard]] QString whoWorks() const;
  [[nodiscard]] bool whoWaits() const;
  [[nodiscard]] bool isHeldBack() const { return computer_.pausedForThem.byUs; }
  [[nodiscard]] bool pausedItself() const { return computer_.pausedForThem.byThem; }

  [[nodiscard]] bool withoutAsking() const { return known_.withoutAsking; }
  [[nodiscard]] bool maySeeScreen() const { return known_.may.screen; }
  [[nodiscard]] bool mayUseMouse() const { return known_.may.mouse; }
  [[nodiscard]] bool mayUseKeys() const { return known_.may.keys; }
  [[nodiscard]] bool mayUseClipboard() const { return known_.may.clipboard; }
  [[nodiscard]] bool mayShare() const { return known_.may.share; }
  [[nodiscard]] bool mayRunCommands() const { return known_.may.shell; }
  [[nodiscard]] QString wantedCommand() const {
    return QString::fromStdString(computer_.wantsShell);
  }
  [[nodiscard]] int wantedPort() const {
    return computer_.wantsPort ? computer_.wantsPort->port : 0;
  }
  [[nodiscard]] QString wantedPortFor() const {
    return computer_.wantsPort ? QString::fromStdString(computer_.wantsPort->what) : QString{};
  }
  [[nodiscard]] QList<int> ports() const { return {known_.ports.begin(), known_.ports.end()}; }
  [[nodiscard]] QList<int> openPorts() const {
    return {computer_.openPorts.begin(), computer_.openPorts.end()};
  }
  [[nodiscard]] bool staysAwake() const { return computer_.staysAwake.value_or(false); }
  [[nodiscard]] int quality() const {
    return known_.quality ? static_cast<int>(*known_.quality) : 0;
  }
  [[nodiscard]] int perSecond() const { return known_.perSecond.value_or(0); }
  [[nodiscard]] int leastPerSecond() const { return known_.leastPerSecond.value_or(0); }
  [[nodiscard]] int shownQuality() const { return static_cast<int>(stream_.quality); }
  [[nodiscard]] int shownPerSecond() const { return stream_.perSecond; }
  [[nodiscard]] int shownLeastPerSecond() const { return stream_.leastPerSecond; }

  [[nodiscard]] QAbstractItemModel* talk() { return &talk_; }
  [[nodiscard]] QAbstractItemModel* files() { return &files_; }

  // For what shows its screen, and uses it.
  void show(const video::Picture& picture) { emit pictureCame(picture); }
  void control(const app::Node::Control& use) const { controller()(use); }
  void pressWithCommand(input::Key key);
  // The same from any thread, and also when this is gone.
  using Controller = std::function<void(app::Node::Control use)>;
  [[nodiscard]] Controller controller() const;

  void setName(const QString& name);
  void setRoute(Route route);
  void setPaused(bool on);
  void setControls(bool on);
  void setClipboard(bool on);
  void setListens(bool on);
  void setSpeaks(bool on);
  void setScreen(int index);
  void setHeldBack(bool on);
  void setWithoutAsking(bool on);
  void setMaySeeScreen(bool on);
  void setMayUseMouse(bool on);
  void setMayUseKeys(bool on);
  void setMayUseClipboard(bool on);
  void setMayShare(bool on);
  void setMayRunCommands(bool on);
  Q_INVOKABLE void removePort(int port);
  void setStaysAwake(bool on);
  void setQuality(int quality);
  void setPerSecond(int perSecond);
  void setLeastPerSecond(int leastPerSecond);

public slots:
  void use();
  void start(); // Again, after it was stopped.
  void stop();
  void end(); // Whichever of the two uses the other.
  void nextScreen();
  void stopShowing();
  void yield(bool on);
  void takeOver(bool on);

  void enter(const QString& code);
  void approve();
  void cancelPairing();

  void refresh();
  void forget();
  void addAddress(const QString& address);

  void say(const QString& text);
  void clearTalk();
  void send(const QUrl& file);
  void save(int id, const QUrl& to);
  void stopFile(int id, bool sending);

signals:
  void driveAsked();
  void changed();
  void pictureCame(const video::Picture& picture);

private:
  void change(std::function<void(app::Use&)> change);
  void changeKnown(std::function<void(app::Known&)> change);

  const Tell tell_;
  const net::Key key_;
  bool isInCall_{};
  bool isRung_{};
  bool isDriven_{};
  bool holdsMouse_{};
  Question question_{Question::Nothing};
  app::Computer computer_;
  app::Known known_;
  app::Stream stream_;
  Rows<session::Said> talk_;
  Rows<session::File> files_;
};

} // namespace view
