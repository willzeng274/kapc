#pragma once

#include "../shortcuts.hpp"

#include <QKeyEvent>

#include <optional>

namespace ui {

// The key by its place on the keyboard, whatever is printed on it.
[[nodiscard]] std::optional<input::Key> toKey(const QKeyEvent& event);
[[nodiscard]] app::Modifiers toModifiers(Qt::KeyboardModifiers modifiers);

} // namespace ui
