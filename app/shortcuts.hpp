#pragma once

#include <input/keys.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>

namespace app {

// What a shortcut can do, also while every other key goes to another computer.
enum class Action : std::uint8_t {
  control, // Gives the mouse and the keyboard back, or takes them again.
  pause,
  fullScreen,
  talk,
  stream,
  show,
  end,
  clipboard,
};
inline constexpr std::size_t kActions = static_cast<std::size_t>(Action::clipboard) + 1;

enum class Modifier : std::uint8_t { shift = 1, control = 2, option = 4, command = 8 };
using Modifiers = std::uint8_t; // Several of them.
[[nodiscard]] constexpr Modifiers operator|(const Modifier one, const Modifier other) {
  return static_cast<Modifiers>(static_cast<int>(one) | static_cast<int>(other));
}
[[nodiscard]] constexpr Modifiers operator|(const Modifiers some, const Modifier other) {
  return static_cast<Modifiers>(some | static_cast<int>(other));
}
// The same for the left and the right key. Nothing if it is another key.
[[nodiscard]] std::optional<Modifier> toModifier(input::Key key);

struct Shortcut {
  input::Key key{};
  Modifiers modifiers{};
  bool operator==(const Shortcut&) const = default;
};
// As it is written in menus.
[[nodiscard]] std::string toText(const Shortcut& shortcut);

// One for each action.
using Shortcuts = std::array<Shortcut, kActions>;
[[nodiscard]] Shortcuts defaultShortcuts();
// Whether an action can have it. Not without a modifier other than Shift, which would
// make a key useless, and not if another action has it.
[[nodiscard]] bool canUse(const Shortcuts& shortcuts, Action action, const Shortcut& shortcut);

// The keyboard here, while it is used for another computer. It never leaves a key
// down there. From any thread.
class Keyboard {
public:
  using Send = std::function<void(input::Key key, bool down)>;
  using Act = std::function<void(Action action)>;
  Keyboard(Send send, Act act) : send_{std::move(send)}, act_{std::move(act)} {}

  void setShortcuts(const Shortcuts& shortcuts);
  void press(input::Key key, bool down);
  // When it is used here again.
  void releaseAll();

private:
  const Send send_;
  const Act act_;
  std::mutex mutex_;
  Shortcuts shortcuts_{defaultShortcuts()};
  std::set<input::Key> down_;        // There.
  std::optional<input::Key> ours_{}; // The key of a shortcut, until it is let go.
};

} // namespace app
