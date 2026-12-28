#pragma once

#include <elements/elements.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace agent {

// What is in a window, as short as an agent can still use it. Whatever only holds other things
// together is left out, and so are texts that say the same as what they are in.
struct Line {
  std::uint32_t id{};
  int depth{};
  std::string text{}; // Like: button Send (disabled)
  bool operator==(const Line&) const = default;
};
[[nodiscard]] std::vector<Line> outline(const elements::Tree& tree);

[[nodiscard]] std::string toText(const std::vector<Line>& lines);

// Only what is different now: + for new, ~ for changed, and the numbers of what is gone. All of it
// if that is not much longer.
[[nodiscard]] std::string changes(const std::vector<Line>& before, const std::vector<Line>& now);

} // namespace agent
