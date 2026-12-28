#include "shortcuts.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace app {
namespace {

using input::Key;

constexpr Key kA = 0x70004;
constexpr Key kZ = 0x7001D;
constexpr Key k1 = 0x7001E;
constexpr Key k9 = 0x70026;
constexpr Key kEscape = 0x70029;
constexpr Key kF1 = 0x7003A;
constexpr Key kF12 = 0x70045;

constexpr Key letter(const char name) {
  return kA + static_cast<Key>(name - 'A');
}

struct Name {
  Key key;
  std::string_view text;
};
constexpr Name kNames[]{
    {0x70027, "0"},      {0x70028, "Return"}, {kEscape, "Esc"},       {0x7002A, "Backspace"},
    {0x7002B, "Tab"},    {0x7002C, "Space"},  {0x7002D, "-"},         {0x7002E, "="},
    {0x7002F, "["},      {0x70030, "]"},      {0x70031, "\\"},        {0x70033, ";"},
    {0x70034, "'"},      {0x70035, "`"},      {0x70036, ","},         {0x70037, "."},
    {0x70038, "/"},      {0x70049, "Insert"}, {0x7004A, "Home"},      {0x7004B, "Page up"},
    {0x7004C, "Delete"}, {0x7004D, "End"},    {0x7004E, "Page down"}, {0x7004F, "→"},
    {0x70050, "←"},      {0x70051, "↓"},      {0x70052, "↑"},
};

std::string nameOf(const Key key) {
  if (key >= kA && key <= kZ) {
    return {static_cast<char>('A' + (key - kA))};
  }
  if (key >= k1 && key <= k9) {
    return {static_cast<char>('1' + (key - k1))};
  }
  if (key >= kF1 && key <= kF12) {
    return "F" + std::to_string(key - kF1 + 1);
  }
  const auto* const found = std::ranges::find(kNames, key, &Name::key);
  return found == std::end(kNames) ? "?" : std::string{found->text};
}

} // namespace

std::optional<Modifier> toModifier(const Key key) {
  if (!input::isModifier(key)) {
    return std::nullopt;
  }
  constexpr Modifier kOrder[]{Modifier::control, Modifier::shift, Modifier::option,
                              Modifier::command};
  return kOrder[(key - input::kFirstModifier) % std::size(kOrder)];
}

std::string toText(const Shortcut& shortcut) {
  constexpr std::pair<Modifier, std::string_view> kTexts[]{
#ifdef __APPLE__
      {Modifier::control, "⌃"},
      {Modifier::option, "⌥"},
      {Modifier::shift, "⇧"},
      {Modifier::command, "⌘"},
#else
      {Modifier::control, "Ctrl+"},
      {Modifier::option, "Alt+"},
      {Modifier::shift, "Shift+"},
      {Modifier::command, "Win+"},
#endif
  };
  std::string text;
  for (const auto& [modifier, name] : kTexts) {
    if ((shortcut.modifiers & static_cast<int>(modifier)) != 0) {
      text += name;
    }
  }
  return text + nameOf(shortcut.key);
}

Shortcuts defaultShortcuts() {
  constexpr auto kAll = Modifier::control | Modifier::option | Modifier::command;
  Shortcuts shortcuts;
  const auto set = [&](const Action action, const Key key) {
    shortcuts[static_cast<std::size_t>(action)] = {key, kAll};
  };
  set(Action::control, kEscape);
  set(Action::pause, letter('S'));
  set(Action::fullScreen, letter('F'));
  set(Action::talk, letter('M'));
  set(Action::stream, 0x70036); // ,
  set(Action::show, letter('X'));
  set(Action::end, letter('E'));
  set(Action::clipboard, letter('C'));
  return shortcuts;
}

bool canUse(const Shortcuts& shortcuts, const Action action, const Shortcut& shortcut) {
  if ((shortcut.modifiers & ~static_cast<int>(Modifier::shift)) == 0 ||
      input::isModifier(shortcut.key)) {
    return false;
  }
  const auto same = std::ranges::find(shortcuts, shortcut);
  return same == shortcuts.end() || same - shortcuts.begin() == static_cast<std::ptrdiff_t>(action);
}

void Keyboard::setShortcuts(const Shortcuts& shortcuts) {
  const std::scoped_lock lock{mutex_};
  shortcuts_ = shortcuts;
}

void Keyboard::press(const Key key, const bool down) {
  std::optional<Action> action;
  {
    const std::scoped_lock lock{mutex_};
    if (ours_ == key) {
      if (!down) {
        ours_.reset();
      }
      return;
    }
    if (down && !input::isModifier(key) && !down_.contains(key)) {
      Shortcut pressed{.key = key};
      for (const auto held : down_) {
        if (const auto modifier = toModifier(held)) {
          pressed.modifiers = pressed.modifiers | *modifier;
        }
      }
      if (const auto found = std::ranges::find(shortcuts_, pressed); found != shortcuts_.end()) {
        action = static_cast<Action>(found - shortcuts_.begin());
        ours_ = key;
      }
    }
    if (!action) {
      if (down) {
        down_.insert(key);
      } else if (down_.erase(key) == 0) {
        return; // It was pressed before the keyboard was used there.
      }
      send_(key, down);
      return;
    }
  }
  act_(*action);
}

void Keyboard::releaseAll() {
  const std::scoped_lock lock{mutex_};
  for (const auto key : std::exchange(down_, {})) {
    send_(key, false);
  }
  ours_.reset();
}

} // namespace app
