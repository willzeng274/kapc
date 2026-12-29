#include "person.hpp"

#include <doctest/doctest.h>

#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTest>

#include <utility>

namespace {

// Goes through all that can be seen, until found says true.
QAccessibleInterface* search(QAccessibleInterface* const from,
                             const std::function<bool(QAccessibleInterface*)>& found) {
  if (from == nullptr || !from->isValid() || from->state().invisible) {
    return nullptr;
  }
  if (found(from)) {
    return from;
  }
  // What is above others comes last.
  for (int child = from->childCount() - 1; child >= 0; --child) {
    if (auto* const result = search(from->child(child), found)) {
      return result;
    }
  }
  return nullptr;
}

} // namespace

QAccessibleInterface* Person::find(const QString& name) const {
  return search(QAccessible::queryAccessibleInterface(window_), [&](auto* const each) {
    return each->text(QAccessible::Name) == name && !each->rect().isEmpty();
  });
}

bool Person::sees(const QString& name) const {
  return find(name) != nullptr;
}

bool Person::canTypeInto(const QString& field) const {
  const auto* const item = find(field);
  return item != nullptr && item->state().focused;
}

QString Person::everything() const {
  QString result;
  search(QAccessible::queryAccessibleInterface(window_), [&](auto* const each) {
    if (const auto name = each->text(QAccessible::Name); !name.isEmpty()) {
      result += name + QStringLiteral(" | ");
    }
    return false;
  });
  return result;
}

QPoint Person::middleOf(const QString& name) const {
  // A panel can be sliding in from outside the window. Click when the
  // target can receive the event and its centre has stopped moving.
  constexpr int kStill = 50; // Milliseconds. Some systems move a window a little later.
  QRect place;
  QElapsedTimer since;
  const bool ready = waitFor([&] {
    auto* const item = find(name);
    if (!item || item->state().disabled || !window_->geometry().contains(item->rect())) {
      place = {};
      return false;
    }
    if (std::exchange(place, item->rect()) != item->rect() || !since.isValid()) {
      since.start();
    }
    return since.elapsed() >= kStill;
  });
  REQUIRE_MESSAGE(ready, "could not click ", name.toStdString(),
                  ", visible: ", everything().toStdString());
  return window_->mapFromGlobal(place.center());
}

void Person::press(const QString& name) {
  QTest::mouseClick(window_, Qt::LeftButton, {}, middleOf(name));
}

void Person::hover(const QString& name) {
  QTest::mouseMove(window_, middleOf(name));
}

void Person::type(const QString& field, const QString& text) {
  press(field);
  REQUIRE(waitFor([&] { return canTypeInto(field); }));
  for (const auto letter : text) {
    QTest::keyClick(window_, letter.toLatin1());
  }
}

void Person::hold(const Qt::Key key, const Qt::KeyboardModifiers modifiers) {
  QTest::keyClick(window_, key, modifiers);
}

void Person::scroll(const int by) {
  const QPoint middle{window_->width() / 2, window_->height() / 2};
  QTest::wheelEvent(window_, middle, {0, by}, {0, by});
}

void Person::takePicture(const QString& name) const {
  if (const auto folder = qEnvironmentVariable("KAPC_PICTURES"); !folder.isEmpty()) {
    QTest::qWait(500); // Until nothing moves.
    window_->grabWindow().save(QDir{folder}.filePath(name + QStringLiteral(".png")));
  }
}

bool waitFor(const std::function<bool()>& happened) {
  constexpr int kPatience = 15'000;
  for (const QDeadlineTimer end{kPatience}; !happened();) {
    if (end.hasExpired()) {
      return false;
    }
    QTest::qWait(5);
  }
  return true;
}
