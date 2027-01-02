#pragma once

#include <QKeySequence>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace ui {

class MainWindow : public QQuickWindow {
  Q_OBJECT
  QML_ELEMENT
  // Room for the buttons of the system, which are in the same row as our title.
  Q_PROPERTY(int titleInset READ titleInset CONSTANT)
  // Those to close it, and so on.
  Q_PROPERTY(bool hasButtons READ hasButtons WRITE setHasButtons NOTIFY hasButtonsChanged)
  // macOS gives the keyboard to nobody but a password field, wherever that is.
  Q_PROPERTY(bool isKeyboardKept READ isKeyboardKept NOTIFY keyboardKeptChanged)

public:
  explicit MainWindow(QWindow* parent = nullptr);
  [[nodiscard]] static int titleInset();
  [[nodiscard]] bool isKeyboardKept() const { return isKeyboardKept_; }
  [[nodiscard]] bool hasButtons() const { return hasButtons_; }
  void setHasButtons(bool on);

  // As it is written in menus.
  Q_INVOKABLE static QString nameOf(const QString& shortcut) {
    return QKeySequence{shortcut}.toString(QKeySequence::NativeText);
  }

public slots:
  // As large as there is room, in the shape of a picture.
  void fit(QSize picture);

signals:
  void keyboardKeptChanged();
  void hasButtonsChanged();

private:
  void showButtons();

  QTimer timer_;
  bool hasButtons_{true};
  bool isKeyboardKept_{};
};

// Above all other windows, also of other programs and in full screen. A click in it
// brings nothing to the front.
class FloatingWindow : public QQuickWindow {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(Place place MEMBER place_ NOTIFY placeChanged)
  Q_PROPERTY(int row MEMBER row_ NOTIFY placeChanged) // From the edge, if there are several.
  Q_PROPERTY(QRect beside MEMBER beside_ NOTIFY placeChanged) // On the desktop.
  Q_PROPERTY(int above MEMBER above_ NOTIFY placeChanged)     // As elements::Window counts them.
  // It is on the same screen as this one, if there is any.
  Q_PROPERTY(QWindow* follows READ follows WRITE setFollows NOTIFY placeChanged)
  Q_PROPERTY(bool floating READ isFloating WRITE setFloating NOTIFY floatingChanged)

public:
  // Corner is at the top right, for a question. Beside is for a hint. With At, its corner is there,
  // right above another window and below what is above that. The mouse goes through both.
  enum Place { Top, Bottom, Corner, Beside, At };
  Q_ENUM(Place)

  explicit FloatingWindow(QWindow* parent = nullptr);
  ~FloatingWindow() override;

  [[nodiscard]] bool isFloating() const { return isFloating_; }
  void setFloating(bool on);
  [[nodiscard]] QWindow* follows() const { return follows_; }
  void setFollows(QWindow* window);
  // Where something in this window is on the desktop.
  Q_INVOKABLE [[nodiscard]] QRect placeOf(const QQuickItem* item) const;

public slots:
  // While a mouse button is down. Follows the mouse until that is let go.
  void startMove();

signals:
  void placeChanged();
  void floatingChanged();

private:
  // Where it belongs, until someone moves it.
  [[nodiscard]] QPoint origin() const;
  [[nodiscard]] QPoint corner() const; // Where it is now.
  [[nodiscard]] QScreen* ownScreen() const;
  void followScreen();
  void applyPlace();

  struct Native;
  std::unique_ptr<Native> native_;
  Place place_{};
  int row_{};
  QPointer<QWindow> follows_;
  QMetaObject::Connection ofScreen_;
  QRect beside_;
  int above_{};
  bool isFloating_{};
  bool wasMoved_{};
  int shownWidth_{};
  int shownHeight_{};
};

} // namespace ui
