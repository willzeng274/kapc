#pragma once

#include <journal/journal.hpp>

#include <exception>
#include <string_view>

namespace journal {

// Does something on a thread of its own. An error there would end the whole program, so it only
// ends this, and says so. False if there was one.
template <typename Work> bool guard(const std::string_view where, const Work& work) {
  try {
    work();
    return true;
  } catch (const std::exception& error) {
    write("error", {{"where", where}, {"what", std::string_view{error.what()}}});
  } catch (...) {
    write("error", {{"where", where}, {"what", "unknown"}});
  }
  return false;
}

} // namespace journal
