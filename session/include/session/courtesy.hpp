#pragma once

#include <desktop/person.hpp>
#include <net/link.hpp>

#include <cstdint>
#include <functional>
#include <optional>

namespace session {

// Whose turn it is on a computer that a program uses too. A person never has to wait: what they
// touch is theirs, and the program goes on once they are away or say so.
class Courtesy {
public:
  using Look = std::function<std::optional<desktop::LastInput>()>;
  explicit Courtesy(Look look = desktop::lastInput) : look_{std::move(look)} {}

  // Whether the program may do something now in this window, or with the mouse and the keyboard of
  // the person if there is none.
  [[nodiscard]] bool mayUse(std::optional<std::uint32_t> window, net::Time now);
  // After it used those of the person. The system counts that as if the person had.
  void used(net::Time now);
  // The person says so.
  void yield(net::Time now);
  void goOn(net::Time now);

  [[nodiscard]] bool isYielding() const { return isYielding_; }
  // Whether the program did something lately, or wants to go on.
  [[nodiscard]] bool isWorking(net::Time now) const;
  [[nodiscard]] std::uint32_t window() const { return window_.value_or(0); }
  // Since the person last did something.
  [[nodiscard]] std::chrono::milliseconds quiet(net::Time now) const;
  // Returns when to call it again.
  net::Time update(net::Time now);

private:
  struct Seen {
    net::Time moved{net::Time::min()};
    net::Time pressed{net::Time::min()};
    std::uint32_t front{};
  };
  void look(net::Time now);

  const Look look_;
  Seen person_;
  std::optional<std::uint32_t> window_{}; // That the program is in. 0 for the mouse of the person.
  net::Time programAt_{net::Time::min()}; // When it last did something.
  net::Time usedAt_{net::Time::min()};    // The same with the mouse of the person.
  net::Time from_{net::Time::min()};      // What the person did before that does not matter.
  net::Time leftAt_{};                    // When the person last had the window of the program.
  net::Time lookAt_{};
  bool isYielding_{};
};

} // namespace session
