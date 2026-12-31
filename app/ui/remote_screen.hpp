#pragma once

#include "../view/program.hpp"

#include <input/injector.hpp>
#include <input/mouse_fence.hpp>
#include <input/mouse_hold.hpp>

#include <QCursor>
#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <optional>

#if defined(__APPLE__) || defined(_WIN32)
#include <input/key_grab.hpp>
#else
#include "key_grab_linux.hpp"
#endif

namespace ui {

// The screen of the computer that we use. After a click on it the mouse and the keyboard work there
// and not here, until the shortcut gives both back or another program comes to the front.
class RemoteScreen : public QQuickItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(view::Program* program READ program WRITE setProgram NOTIFY programChanged REQUIRED)
  // Whether there is something to see yet, and how large that screen is. Pictures of it
  // can be smaller, and that changes all the time.
  Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY pictureSizeChanged)
  Q_PROPERTY(QSize pictureSize READ pictureSize NOTIFY pictureSizeChanged)
  // The mouse pointer of the other computer, while someone else moves it.
  Q_PROPERTY(bool showsPointer READ showsPointer NOTIFY pointerChanged)
  Q_PROPERTY(QPointF pointerAt READ pointerAt NOTIFY pointerChanged) // From 0 to 1.
  Q_PROPERTY(QString pointerOf READ pointerOf NOTIFY pointerChanged)

public:
  explicit RemoteScreen(QQuickItem* parent = nullptr);
  ~RemoteScreen() override;

  [[nodiscard]] view::Program* program() const { return program_; }
  void setProgram(view::Program* program);
  [[nodiscard]] bool hasPicture() const { return shown_.has_value(); }
  [[nodiscard]] QSize pictureSize() const { return size_; }

  [[nodiscard]] bool showsPointer() const { return otherPointer_.has_value(); }
  [[nodiscard]] QPointF pointerAt() const {
    return otherPointer_ ? QPointF{otherPointer_->x, otherPointer_->y} : QPointF{};
  }
  [[nodiscard]] QString pointerOf() const {
    return otherPointer_ ? QString::fromStdString(otherPointer_->who) : QString{};
  }

  // The keyboard works on the other computer now, wherever Qt sends the keys.
  [[nodiscard]] static bool hasKeyboard() { return holder_ != nullptr; }

signals:
  void programChanged();
  void pictureSizeChanged();
  void pointerChanged();

protected:
  QSGNode* updatePaintNode(QSGNode* before, UpdatePaintNodeData* data) override;
  void geometryChange(const QRectF& now, const QRectF& before) override;
  void itemChange(ItemChange change, const ItemChangeData& data) override;
  void hoverEnterEvent(QHoverEvent* event) override;
  void hoverMoveEvent(QHoverEvent* event) override;
  void hoverLeaveEvent(QHoverEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void mouseUngrabEvent() override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void keyReleaseEvent(QKeyEvent* event) override;
  bool event(QEvent* event) override;

private:
  void show(const video::Picture& picture);
  // Works out who the mouse and the keyboard are for, after anything changed.
  void follow();
  void setHolding(bool on);
  void setLocks(const input::Locks& locks);
  void updateSize();
  void showPointer();
  void holdMouse();
  void drive();
  void setFence();
  [[nodiscard]] QString shortcutBack() const;
  enum class Cursor { ofSystem, ofOther, none };
  void setPointer(Cursor next);
  void move(const QPointF& to);
  void press(QMouseEvent* event, bool down);
  void releaseButtons();
  void key(QKeyEvent* event, bool down);
  [[nodiscard]] view::Device* device() const;
  // Whether the mouse and the keyboard may work there at all now.
  [[nodiscard]] bool canControl() const;

  static RemoteScreen* holder_;

  QPointer<view::Program> program_;
  QPointer<view::Device> device_;
  std::optional<video::Picture> shown_;
  QSize size_;
  bool isNew_{};
  bool wantsToDrive_{};
  bool isDriving_{};
  bool isTold_{}; // How to get both back.
  std::optional<input::MouseFence::Area> fenced_;
  std::unique_ptr<input::MouseFence> fence_;
  std::set<input::Button> buttons_;
  int clicks_{};
  QElapsedTimer sinceClick_;
  QPointF clickedAt_;
  Cursor cursor_{};
  std::shared_ptr<const desktop::Pointer> pointer_; // What the one of this computer looks like.
  std::optional<session::SeenPointer> otherPointer_;
  QElapsedTimer sinceMove_;
  QPointF movedAt_; // On the desktop.
  std::unique_ptr<input::MouseHold> hold_;
  // Where the keys go. Only changes while there is no grab, which uses another thread.
  view::Device::Controller keysTo_;
  std::unique_ptr<app::Keyboard> keyboard_;
  std::optional<input::SwipeMove> swiping_; // Only by the thread of the grab, while there is one.
  std::optional<input::Locks> locks_;       // As they should be there.
#if defined(__APPLE__) || defined(_WIN32)
  std::unique_ptr<input::KeyGrab> grab_;
#else
  std::unique_ptr<KeyGrab> grab_;
#endif
};

} // namespace ui
