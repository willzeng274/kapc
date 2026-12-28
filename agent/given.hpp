#pragma once

#include <input/injector.hpp>
#include <session/commands.hpp>

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <string>

namespace agent {

// What an agent gave to a tool. All of these throw a Problem that it can do something about.
[[nodiscard]] std::string textIn(const nlohmann::json& given, const char* name);
[[nodiscard]] std::int64_t numberIn(const nlohmann::json& given, const char* name,
                                    std::int64_t otherwise);
// As windows and elements have it.
[[nodiscard]] std::uint32_t idIn(const nlohmann::json& given, const char* name);
[[nodiscard]] bool isIn(const nlohmann::json& given, const char* name, bool otherwise);
[[nodiscard]] std::uint16_t portIn(const nlohmann::json& given, const char* name);
[[nodiscard]] input::Button buttonIn(const nlohmann::json& given);

// Up to 32 hexadecimal digits. Those that are left out are zeros.
[[nodiscard]] session::CommandId commandIn(const nlohmann::json& given);
[[nodiscard]] std::string toHex(const session::CommandId& id);

} // namespace agent
