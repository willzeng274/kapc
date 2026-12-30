#pragma once

#include <QAccessible>
#include <QQuickWindow>
#include <QString>

#include <functional>
#include <vector>

// Someone in front of a window, and of the question above others that belongs to it. Finds things
// by what a screen reader would call them, and uses the mouse and the keyboard, so what cannot be
// seen or reached cannot be used.
class Person {
public:
  explicit Person(QQuickWindow* window) : window_{window} {}
  [[nodiscard]] QQuickWindow* window() const { return window_; }

  // Whether something with this name can be seen now.
  [[nodiscard]] bool sees(const QString& name) const;
  [[nodiscard]] bool canTypeInto(const QString& field) const;
  // Waits until it is there. Fails the test if it does not come.
  void press(const QString& name);
  // Only the mouse, without a click.
  void hover(const QString& name);
  void type(const QString& field, const QString& text);
  // In the middle of the window, up or down by so many pixels.
  void scroll(int by);
  void hold(Qt::Key key, Qt::KeyboardModifiers modifiers = {});

  // All that can be seen, for when a test fails.
  [[nodiscard]] QString everything() const;
  // Only if KAPC_PICTURES names a folder.
  void takePicture(const QString& name) const;

private:
  // Waits until it is there and does not move. In the window.
  struct Spot {
    QQuickWindow* window{};
    QPoint middle{};
  };
  [[nodiscard]] Spot middleOf(const QString& name) const;
  [[nodiscard]] std::vector<QQuickWindow*> windows() const;
  struct Found {
    QQuickWindow* window{};
    QAccessibleInterface* item{};
  };
  [[nodiscard]] Found find(const QString& name) const;

  QQuickWindow* window_;
};

// Lets every program in this process go on until something happened. False if it did
// not within some seconds.
bool waitFor(const std::function<bool()>& happened);
