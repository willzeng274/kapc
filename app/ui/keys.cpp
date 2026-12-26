#include "keys.hpp"

namespace ui {

std::optional<input::Key> toKey(const QKeyEvent& event) {
#if defined(__APPLE__)
  return input::toKey(static_cast<int>(event.nativeVirtualKey()));
#elif defined(_WIN32)
  // Windows puts the 0xE0 of the extended keys into a bit of its own.
  constexpr quint32 kExtended = 0x100;
  const auto code = event.nativeScanCode();
  return input::toKey(static_cast<int>((code & kExtended) != 0 ? 0xE000 | (code & 0xFF) : code));
#else
  // X11 counts the codes of Linux from here.
  constexpr int kFirst = 8;
  return input::toKey(static_cast<int>(event.nativeScanCode()) - kFirst);
#endif
}

app::Modifiers toModifiers(const Qt::KeyboardModifiers modifiers) {
#ifdef __APPLE__
  // Qt swaps these two, so that the shortcuts of most programs fit.
  constexpr auto kControl = Qt::MetaModifier;
  constexpr auto kCommand = Qt::ControlModifier;
#else
  constexpr auto kControl = Qt::ControlModifier;
  constexpr auto kCommand = Qt::MetaModifier;
#endif
  app::Modifiers result = 0;
  const auto add = [&](const Qt::KeyboardModifier modifier, const app::Modifier ours) {
    if (modifiers.testFlag(modifier)) {
      result = result | ours;
    }
  };
  add(Qt::ShiftModifier, app::Modifier::shift);
  add(kControl, app::Modifier::control);
  add(Qt::AltModifier, app::Modifier::option);
  add(kCommand, app::Modifier::command);
  return result;
}

} // namespace ui
