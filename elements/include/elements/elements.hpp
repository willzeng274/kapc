#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// What is in the windows of this computer, as screen readers know it: buttons, fields and texts
// with their names and places. Accessibility on macOS, UI Automation on Windows and AT-SPI on
// Linux tell nearly the same.
namespace elements {

// In the units that the mouse uses, on the desktop.
struct Place {
  int left{};
  int top{};
  int width{};
  int height{};
  bool operator==(const Place&) const = default;
};

struct Window {
  std::uint32_t id{};
  std::string app{};
  std::string title{};
  Place place{};
  bool isFront{};          // It has the keyboard.
  std::uint32_t process{}; // Of its program. Only known on the computer itself.
  bool operator==(const Window&) const = default;
};

enum class Role : std::uint8_t {
  other = 1,
  group,
  window,
  button,
  checkBox,
  radioButton,
  field, // For text.
  password,
  text,
  heading,
  link,
  image,
  list,
  row, // Of a list, a table or a tree.
  cell,
  table,
  tab,
  menu,
  menuItem,
  choice, // Shows a list to choose from.
  slider,
  toolbar,
  web, // A page in a browser.
};
[[nodiscard]] std::string_view nameOf(Role role);

struct Element {
  std::uint32_t id{};     // The same for as long as it exists.
  std::uint32_t parent{}; // Comes before it. 0 for the first.
  Role role{Role::other};
  std::string name{};
  std::string value{}; // Never of a password.
  Place place{};
  bool isEnabled{true};
  bool isFocused{};
  bool isSelected{}; // Or checked.
  bool canPress{};
  bool canFill{};
  bool operator==(const Element&) const = default;
};

struct Tree {
  std::vector<Element> elements{}; // From the top, each after the one it is in.
  bool isWhole{true};              // False if there was more than anyone wants.
};

enum class Act : std::uint8_t {
  press = 1,
  menu,  // As the right mouse button does.
  focus, // Its window comes to the front.
  fill,  // Replaces what is in it.
  show,  // Scrolls to it.
};

// Someone can do something about it, such as allow it in the settings.
class Problem : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Asks other programs, and some take seconds to answer. So it has to be used on a thread of its
// own, and always on the same. Every function throws a Problem if it does not work.
class Reader {
public:
  virtual ~Reader() = default;
  // Without those of this program, which would have to answer itself.
  [[nodiscard]] virtual std::vector<Window> windows() = 0;
  // Without what is not in sight.
  [[nodiscard]] virtual Tree read(std::uint32_t window) = 0;
  // With an element from the last time that this window was read. The app stays where it is, also
  // behind others.
  virtual void act(std::uint32_t window, std::uint32_t element, Act act,
                   const std::string& text) = 0;

  // For what only works there. Whoever sits there notices.
  virtual void bringToFront(std::uint32_t window) = 0;

  // How a field is right now.
  struct Field {
    Role role{Role::other};
    bool hasKeyboard{};                   // What someone types goes there.
    std::optional<std::size_t> letters{}; // In it. Nothing if the app does not say.
  };
  [[nodiscard]] virtual Field field(std::uint32_t window, std::uint32_t element) = 0;
  // What has the keyboard, like: field Search in 1Password. Without what is in it.
  [[nodiscard]] virtual std::string keyboardOwner() = 0;

  // The one of this system.
  [[nodiscard]] static std::unique_ptr<Reader> make();
};

} // namespace elements
