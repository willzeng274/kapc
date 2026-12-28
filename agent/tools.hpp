#pragma once

#include <nlohmann/json_fwd.hpp>

namespace agent {

// What the tools are and need, for an agent. In the same order each time, so that what a model
// read before does not have to be read again.
[[nodiscard]] nlohmann::json tools(bool withPorts);

} // namespace agent
