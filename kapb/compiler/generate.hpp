#pragma once

#include "schema.hpp"

#include <string>

namespace kapb::compiler {

// The C++ header for a schema.
[[nodiscard]] std::string generate(const Schema& schema);

} // namespace kapb::compiler
