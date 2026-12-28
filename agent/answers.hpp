#pragma once

#include <node.hpp>

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace agent {

// What an agent reads. Every word costs it time and money again with each step that it takes
// later, so these say only what it needs to go on.

[[nodiscard]] nlohmann::json describe(const app::Computer& device);

// Its output and how it is. From is where the agent wants to read on.
[[nodiscard]] std::string describe(const session::Order& order, std::optional<std::uint64_t> from);

// What a terminal would show in the end: without colours, and only the last state of a line that
// was written over, such as a progress bar.
[[nodiscard]] std::string toPlain(std::string_view output);

} // namespace agent
