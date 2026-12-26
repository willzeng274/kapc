#pragma once

#include "schema.hpp"

#include <string>
#include <vector>

namespace kapb::compiler {

// Why computers using the old and the new schema would misunderstand each
// other. Empty when they would not.
//
// What may change: new messages, fields marked "added" at the end of a message, and new
// enum values. Send a new enum value only to a computer known to have it,
// because an older one refuses the whole message.
[[nodiscard]] std::vector<std::string> findBreakingChanges(const Schema& before,
                                                           const Schema& after);

} // namespace kapb::compiler
