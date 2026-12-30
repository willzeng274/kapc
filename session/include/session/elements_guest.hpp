#pragma once

#include <behind/behind.hpp>
#include <elements/elements.hpp>
#include <image/image.hpp>
#include <net/link.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace session {

// Of something that was done.
struct Outcome {
  std::string why{}; // It did not work. Empty if it did.
  bool isTaken{};    // Because the person there uses it now.
};

// Asks what is in the windows of another computer. Each question gets a number, and one answer.
class ElementsGuest {
public:
  // What someone waited for. The element is 0 if there is none.
  struct Awaited {
    bool happened{};
    std::uint32_t window{};
    std::uint32_t element{};
  };
  using Content =
      std::variant<Outcome, std::vector<elements::Window>, elements::Tree, Awaited, image::Image>;
  struct Answer {
    std::uint32_t number{};
    Content content{};
  };

  std::uint32_t askWindows(net::Link& link);
  // Not before nothing changed for a while, but no longer than most.
  std::uint32_t askElements(std::uint32_t window, std::chrono::milliseconds calm,
                            std::chrono::milliseconds most, net::Link& link);
  struct Wanted {
    std::uint32_t window{}; // 0 for any of the app.
    std::string app{};      // The one in front if empty.
    std::optional<elements::Role> role{};
    std::string name{}; // Or of what is in it. A part of it if none is the same.
    bool isGone{};
    std::chrono::milliseconds steady{}; // It has to be so for this long.
    std::chrono::milliseconds most{};
  };
  // The answer comes as soon as it is so, or when the time is over.
  std::uint32_t await(const Wanted& wanted, net::Link& link);
  // Presses keys, but stops as soon as they would go anywhere else. A secret only goes into a
  // password field, in place of what is there.
  std::uint32_t type(std::uint32_t window, std::uint32_t element, const std::string& text,
                     bool isSecret, net::Link& link);
  std::uint32_t act(std::uint32_t window, std::uint32_t element, elements::Act what,
                    const std::string& text, net::Link& link);
  // How a window looks, also behind others.
  std::uint32_t askPicture(std::uint32_t window, net::Link& link);
  // What someone does with the mouse and the keyboard, only for this window. The person there goes
  // on with their own.
  struct Click {
    behind::Place at{};
    input::Button button{input::Button::left};
    int times{1};
  };
  struct Drag {
    behind::Place from{};
    behind::Place to{};
  };
  struct Scrolling {
    behind::Place at{};
    int right{}; // As input::Injector counts it.
    int down{};
  };
  // Without a click, for what only shows under the mouse.
  struct Point {
    behind::Place at{};
  };
  using Keys = std::vector<input::Key>;
  struct ToFront {}; // For what only works there.
  // Starts an app, or opens something with it, behind others. In no window.
  struct Open {
    std::string app{}; // The usual one if empty.
    std::string what{};
  };
  using Use = std::variant<Click, Drag, Scrolling, Point, Keys, std::string, ToFront,
                           Open>; // A string is text.
  std::uint32_t use(std::uint32_t window, const Use& what, net::Link& link);

  // Nothing if the message is about something else.
  [[nodiscard]] static std::optional<Answer> on(net::ByteView message);

private:
  std::uint32_t number_{};
};

} // namespace session
