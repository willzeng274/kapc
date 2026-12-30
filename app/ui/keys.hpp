#pragma once

#include "../shortcuts.hpp"

#include <input/injector.hpp>

#include <QKeyEvent>

#include <optional>

namespace ui {

// The key by its place on the keyboard, whatever is printed on it.
[[nodiscard]] std::optional<input::Key> toKey(const QKeyEvent& event);
#if !defined(__APPLE__) && !defined(_WIN32)
// As they were when it was pressed.
[[nodiscard]] input::Locks locksIn(const QKeyEvent& event);
#endif
[[nodiscard]] app::Modifiers toModifiers(Qt::KeyboardModifiers modifiers);

} // namespace ui
