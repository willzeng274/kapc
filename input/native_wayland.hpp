#pragma once

#include <input/native.hpp>

#include <cstddef>
#include <string>

namespace input {

// Nothing before the user allowed it.
[[nodiscard]] std::unique_ptr<Injector::Native> makeWayland();

// The next letter of UTF-8, as X11 and Wayland number them.
[[nodiscard]] unsigned long takeSymbol(const std::string& text, std::size_t& at);

} // namespace input
