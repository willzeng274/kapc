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
// What brings computers together that cannot reach each other. The settings or KAPC_RELAY name
// another one.
[[nodiscard]] std::string relay(const std::string& ofSettings);
// The same for an invitation. Empty if it is the usual one, or if only this network has it. Then
// it is another way to the usual one.
[[nodiscard]] std::string relayForOthers(const std::string& ofSettings);
// What tells this computer how others on the internet see it. KAPC_STUN names others, with
// spaces between them.
[[nodiscard]] std::vector<std::string> stunServers();

} // namespace app
