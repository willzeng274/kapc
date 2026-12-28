#pragma once

#include <string_view>

namespace journal {

// Of the source that this program was built from. Ends with -dirty if something else was in it.
[[nodiscard]] std::string_view commit();

} // namespace journal
