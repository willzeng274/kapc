#include "person.hpp"

#include "../ui/windows.hpp"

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

std::vector<QQuickWindow*> Person::windows() const {
  std::vector<QQuickWindow*> result{window_};
  for (auto* const each : window_->findChildren<ui::FloatingWindow*>()) {
    if (each->isFloating() && each->property("place") == ui::FloatingWindow::Corner) {
      result.push_back(each);
    }
  }
  return result;
}

Person::Found Person::find(const QString& name) const {
  for (auto* const window : windows()) {
    if (auto* const item =
            search(QAccessible::queryAccessibleInterface(window), [&](auto* const each) {
              return each->text(QAccessible::Name) == name && !each->rect().isEmpty();
            })) {
      return {window, item};
    }
  }
  return {};
}

bool Person::sees(const QString& name) const {
  return find(name).item != nullptr;
}

bool Person::canTypeInto(const QString& field) const {
  const auto* const item = find(field).item;
  return item != nullptr && item->state().focused;
}

QString Person::everything() const {
  QString result;
  for (auto* const window : windows()) {
    search(QAccessible::queryAccessibleInterface(window), [&](auto* const each) {
      if (const auto name = each->text(QAccessible::Name); !name.isEmpty()) {
        result += name + QStringLiteral(" | ");
      }
      return false;
    });
  }
  return result;
}

Person::Spot Person::middleOf(const QString& name) const {
  // A panel can be sliding in from outside the window. Click when the
  // target can receive the event and its centre has stopped moving.
  constexpr int kStill = 50; // Milliseconds. Some systems move a window a little later.
  QRect place;
  QQuickWindow* window = nullptr;
  QElapsedTimer since;
  const bool ready = waitFor([&] {
    const auto found = find(name);
    if (found.item == nullptr || found.item->state().disabled ||
        !found.window->geometry().contains(found.item->rect())) {
      place = {};
      return false;
    }
    if (std::exchange(place, found.item->rect()) != found.item->rect() ||
        std::exchange(window, found.window) != found.window || !since.isValid()) {
      since.start();
    }
    return since.elapsed() >= kStill;
  });
  REQUIRE_MESSAGE(ready, "could not click ", name.toStdString(),
                  ", visible: ", everything().toStdString());
  return {window, window->mapFromGlobal(place.center())};
}

void Person::press(const QString& name) {
  const auto [window, middle] = middleOf(name);
  QTest::mouseClick(window, Qt::LeftButton, {}, middle);
}

void Person::hover(const QString& name) {
  const auto [window, middle] = middleOf(name);
  QTest::mouseMove(window, middle);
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
    windows().back()->grabWindow().save(QDir{folder}.filePath(name + QStringLiteral(".png")));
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
