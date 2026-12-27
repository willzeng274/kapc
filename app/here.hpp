#pragma once

#include <filesystem>
#include <string>

namespace app {

// Where everything about this computer is stored. The same for every program of kapc, so
// that they are one computer for the others. Only one of them can run at a time.
[[nodiscard]] std::filesystem::path folder();
// How others see this computer, until the user gives it another name.
[[nodiscard]] std::string computerName();

} // namespace app
