#pragma once

#include <elements/elements.hpp>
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
  using Content = std::variant<Outcome, std::vector<elements::Window>, elements::Tree, Awaited>;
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

  // Nothing if the message is about something else.
  [[nodiscard]] static std::optional<Answer> on(net::ByteView message);

private:
  std::uint32_t number_{};
};

} // namespace session
