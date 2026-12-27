#pragma once

#include <input/keys.hpp>

#include <optional>
#include <string>
#include <vector>

namespace agent {

// What people write for keys that are pressed together, like cmd+shift+t or enter. Nothing if
// it is not that.
[[nodiscard]] std::optional<std::vector<input::Key>> toKeys(const std::string& text);

} // namespace agent
