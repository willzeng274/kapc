#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace app {

// Where everything about this computer is stored. The same for every program of kapc, so
// that they are one computer for the others. Only one of them can run at a time.
[[nodiscard]] std::filesystem::path folder();
// How others see this computer, until the user gives it another name.
[[nodiscard]] std::string computerName();
// What brings computers together that cannot reach each other. KAPC_RELAY names another one.
[[nodiscard]] std::string relay();
// What tells this computer how others on the internet see it. KAPC_STUN names others, with
// spaces between them.
[[nodiscard]] std::vector<std::string> stunServers();

} // namespace app
