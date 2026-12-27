#include "server.hpp"

#include "image.hpp"
#include "keys.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <functional>
#include <iomanip>
#include <sstream>
#include <utility>

namespace agent {
namespace {

using nlohmann::json;

constexpr const char* kProtocol = "2025-06-18";
constexpr int kNoSuchMethod = -32601; // JSON-RPC 2.0, 5.1
constexpr int kNotJson = -32700;

constexpr const char* kInstructions =
    "Lets you see and use the devices of the person you work for. Take a picture first, because "
    "places are in pixels of the last one. Every action returns a new picture once the screen is "
    "calm, so there is no need to wait or to look again. If a tool says that someone has to allow "
    "something, tell the person and try again later. Use write for text and press for shortcuts.";

json text(const std::string& what) {
  return {{"type", "text"}, {"text", what}};
}

struct Field {
  const char* name;
  const char* type;
  const char* description;
  bool isNeeded{true};
};

json tool(const char* const name, const char* const description, const std::vector<Field>& fields) {
  json properties = json::object();
  json needed = json::array();
  for (const auto& field : fields) {
    properties[field.name] = {{"type", field.type}, {"description", field.description}};
    if (field.isNeeded) {
      needed.push_back(field.name);
    }
  }
  return {{"name", name},
          {"description", description},
          {"inputSchema", {{"type", "object"}, {"properties", properties}, {"required", needed}}}};
}

json tools() {
  const Field device{"device", "string", "Its name or id, from devices"};
  const Field x{"x", "number", "Pixels from the left of the last picture"};
  const Field y{"y", "number", "Pixels from the top of the last picture"};
  return json::array(
      {tool("devices",
            "Lists the devices: whether each is online or when it last was, its address, delay, "
            "system, battery, whether it is locked, and what it allows. Costs nothing, so look "
            "here before you use one. One that sleeps or lost its network shows as offline within "
            "15 seconds.",
            {}),
       tool("invite",
            "Adds a device. Gives a text that the person opens there. It works once and for an "
            "hour.",
            {}),
       tool("share",
            "Lets the agent of someone else use a device too. First that agent makes an "
            "invitation. It can do at most what you may do there, and a person can allow less. "
            "Using forget there, or here for the device itself, ends it.",
            {device,
             {"invitation", "string", "The text from invite of the other agent"},
             {"screen", "boolean", "Let it see the screen. true if left out", false},
             {"input", "boolean", "Let it use the mouse and keyboard. true if left out", false},
             {"hours", "integer", "Ends after so many. Never if left out", false}}),
       tool("forget", "Removes a device. It has to be invited again after that.", {device}),
       tool("look", "Takes a picture of the screen.",
            {device,
             {"screen", "integer", "Which one, from devices. The last one if left out", false}}),
       tool("click", "Clicks with the mouse.",
            {device,
             x,
             y,
             {"button", "string", "left, right or middle. left if left out", false},
             {"times", "integer", "2 for a double click. 1 if left out", false}}),
       tool("move", "Moves the mouse there without a click, for example to see a hint.",
            {device, x, y}),
       tool("drag", "Holds the left button down from one place to another.",
            {device, x, y, {"to_x", "number", "Where to let go"}, {"to_y", "number", "The same"}}),
       tool("scroll", "Turns the mouse wheel at a place.",
            {device,
             x,
             y,
             {"down", "integer", "Steps down, or up if it is negative", false},
             {"right", "integer", "Steps to the right, or left if it is negative", false}}),
       tool("write",
            "Writes text where the cursor is. A new line presses enter. Linux with Wayland leaves "
            "out letters that its keyboard does not have, so look at the result there.",
            {device, {"text", "string", "What to write"}}),
       tool("press", "Presses keys together.",
            {device, {"keys", "string", "Such as enter, cmd+c or ctrl+shift+t"}}),
       tool("stop", "Stops using a device now. This happens by itself after a minute.", {device})});
}

json success(const json& id, json result) {
  return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
}

json failure(const json& id, const int code, const std::string& what) {
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", what}}}};
}

std::string stringIn(const json& given, const char* const name) {
  const auto found = given.find(name);
  if (found == given.end() || !found->is_string()) {
    throw Problem{std::string{name} + " is missing, or is not a text."};
  }
  return found->get<std::string>();
}

int numberIn(const json& given, const char* const name, const int otherwise) {
  const auto found = given.find(name);
  if (found == given.end() || found->is_null()) {
    return otherwise;
  }
  if (!found->is_number()) {
    throw Problem{std::string{name} + " is not a number."};
  }
  return found->get<int>();
}

bool isIn(const json& given, const char* const name) {
  const auto found = given.find(name);
  if (found != given.end() && !found->is_boolean()) {
    throw Problem{std::string{name} + " is neither true nor false."};
  }
  return found == given.end() || found->get<bool>();
}

input::Button buttonIn(const json& given) {
  const auto name = given.contains("button") ? stringIn(given, "button") : "left";
  constexpr std::array kButtons{std::pair{"left", input::Button::left},
                                std::pair{"right", input::Button::right},
                                std::pair{"middle", input::Button::middle}};
  for (const auto& [each, button] : kButtons) {
    if (name == each) {
      return button;
    }
  }
  throw Problem{"There is no button called " + name + "."};
}

const char* toText(const session::Allows allows) {
  switch (allows) {
  case session::Allows::no:
    return "not yet, the person is asked when you try";
  case session::Allows::yes:
    return "yes";
  case session::Allows::notTheSystem:
    return "the person said yes, but the system does not allow it yet";
  }
  return "unknown";
}

// In UTC, as in ISO 8601.
std::string toText(const std::chrono::system_clock::time_point time) {
  const auto seconds = std::chrono::system_clock::to_time_t(time);
  std::ostringstream out;
  out << std::put_time(std::gmtime(&seconds), "%FT%TZ");
  return out.str();
}

json describe(const app::Computer& device) {
  const bool isOnline = device.stage == app::Stage::connected;
  json result{{"name", device.name}, {"id", idOf(device.key)}, {"online", isOnline}};
  if (!isOnline) {
    if (device.lastSeen != std::chrono::system_clock::time_point{}) {
      result["last_seen"] = toText(device.lastSeen);
    }
    return result;
  }
  result["address"] = device.address;
  result["route"] = device.path == app::Path::relay       ? "relay"
                    : device.path == app::Path::tailscale ? "tailscale"
                    : device.path == app::Path::direct    ? "direct"
                                                          : "local network";
  result["round_trip_ms"] = std::round(static_cast<double>(device.roundTrip.count()) / 100) / 10;
  if (const auto& about = device.about) {
    const auto& status = about->status;
    result["system"] = status.system;
    result["locked"] = status.isLocked;
    if (status.battery) {
      result["battery"] = {{"percent", *status.battery}, {"charging", status.isCharging}};
    }
    if (about->isClosed) {
      result["stopped"] = "Someone there pressed the stop key. Ask them before you try again.";
    }
    result["allows"] = {{"screen", toText(about->screen)},
                        {"input", toText(about->input)},
                        {"share", toText(about->share)}};
  }
  if (device.use) {
    result["in_use_by_you"] = true;
    for (const auto& screen : device.screens) {
      result["screens"].push_back({{"screen", screen.id},
                                   {"name", screen.name},
                                   {"width", screen.pixels.width},
                                   {"height", screen.pixels.height}});
    }
  }
  return result;
}

} // namespace

Server::Server(Devices& devices, std::vector<std::string> addresses)
    : devices_{devices}, addresses_{std::move(addresses)} {}

std::optional<std::string> Server::handle(const std::string& message) {
  const auto request = json::parse(message, nullptr, false);
  // Letters that are not UTF-8 can come from the name of a device.
  const auto write = [](const json& answer) {
    return answer.dump(-1, ' ', false, json::error_handler_t::replace);
  };
  if (!request.is_object()) {
    return write(failure(nullptr, kNotJson, "This is not a message in JSON."));
  }
  if (!request.contains("id")) {
    return std::nullopt; // Only tells something.
  }
  const auto& id = request["id"];
  const auto method = request.value("method", "");
  const auto given = request.value("params", json::object());
  if (method == "initialize") {
    return write(success(id, {{"protocolVersion", given.value("protocolVersion", kProtocol)},
                              {"capabilities", {{"tools", json::object()}}},
                              {"serverInfo", {{"name", "kapc"}, {"version", KAPC_VERSION}}},
                              {"instructions", kInstructions}}));
  }
  if (method == "ping") {
    return write(success(id, json::object()));
  }
  if (method == "tools/list") {
    return write(success(id, {{"tools", tools()}}));
  }
  if (method != "tools/call") {
    return write(failure(id, kNoSuchMethod, "There is no method called " + method + "."));
  }
  try {
    return write(success(id, {{"content", call(given.value("name", ""),
                                               given.value("arguments", json::object()))}}));
  } catch (const std::exception& error) { // The agent can do something about these.
    return write(success(id, {{"content", {text(error.what())}}, {"isError", true}}));
  }
}

json Server::call(const std::string& tool, const json& given) {
  if (tool == "devices") {
    return list();
  }
  if (tool == "invite") {
    return invite();
  }
  const auto device = stringIn(given, "device");
  if (tool == "forget") {
    devices_.forget(device);
    return json::array({text("Removed.")});
  }
  if (tool == "share") {
    return share(device, given);
  }
  if (tool == "stop") {
    devices_.stop(device);
    return json::array({text("Stopped.")});
  }
  if (tool == "look") {
    return look(device, given);
  }
  if (tool == "click") {
    devices_.click(device, pointIn(device, given), buttonIn(given),
                   std::clamp(numberIn(given, "times", 1), 1, 3));
  } else if (tool == "move") {
    devices_.move(device, pointIn(device, given));
  } else if (tool == "drag") {
    devices_.drag(device, pointIn(device, given), pointIn(device, given, "to_x", "to_y"));
  } else if (tool == "scroll") {
    devices_.scroll(device, pointIn(device, given), numberIn(given, "right", 0),
                    numberIn(given, "down", 0));
  } else if (tool == "write") {
    devices_.write(device, stringIn(given, "text"));
  } else if (tool == "press") {
    const auto keys = toKeys(stringIn(given, "keys"));
    if (!keys) {
      throw Problem{"These are not keys. Write them like enter, cmd+c or ctrl+shift+t."};
    }
    devices_.press(device, *keys);
  } else {
    throw Problem{"There is no tool called " + tool + "."};
  }
  return look(device, json::object());
}

json Server::list() {
  json result = json::array();
  for (const auto& device : devices_.list()) {
    result.push_back(describe(device));
  }
  return json::array(
      {text(result.empty() ? "There are no devices yet. Use invite to add one."
                           : result.dump(2, ' ', false, json::error_handler_t::replace))});
}

json Server::invite() {
  const auto invitation = session::toText(devices_.invite(addresses_));
  return json::array(
      {text("Give this to the person, for the device that they want to add:\n\n" + invitation +
            "\n\nWith kapc installed there, they paste it below Add a device. In a terminal it is "
            "kaplet join and then this text. It works for one device and for an hour. Whoever has "
            "it can add a device, so it should only go to them.")});
}

json Server::share(const std::string& device, const json& given) {
  const auto invitation = session::toInvitation(stringIn(given, "invitation"));
  if (!invitation) {
    throw Problem{"This is not an invitation."};
  }
  const bool sees = isIn(given, "screen");
  std::optional<std::chrono::hours> time;
  if (const int hours = numberIn(given, "hours", 0); hours > 0) {
    time = std::chrono::hours{hours};
  }
  const bool isAllowed = devices_.share(
      device,
      {*invitation, {.screen = sees, .input = isIn(given, "input"), .clipboard = false}, time});
  return json::array({text(isAllowed ? "Shared. The device connects to the other agent by itself."
                                     : "The person at " + device +
                                           " is asked whether you may share it. After a yes, it "
                                           "connects to the other agent by itself.")});
}

json Server::look(const std::string& device, const json& given) {
  std::optional<std::uint32_t> screen;
  if (const int number = numberIn(given, "screen", -1); number >= 0) {
    screen = static_cast<std::uint32_t>(number);
  }
  const auto image = toImage(devices_.look(device, screen));
  sizes_[device] = image.size;
  return json::array(
      {{{"type", "image"}, {"data", toBase64(image.jpeg)}, {"mimeType", "image/jpeg"}},
       text(std::to_string(image.size.width) + " x " + std::to_string(image.size.height) +
            " pixels")});
}

Point Server::pointIn(const std::string& device, const json& given, const char* const x,
                      const char* const y) const {
  const auto size = sizes_.find(device);
  if (size == sizes_.end()) {
    throw Problem{"Take a picture of " + device + " first, because places are in its pixels."};
  }
  const auto [width, height] = size->second;
  const int left = numberIn(given, x, -1);
  const int top = numberIn(given, y, -1);
  if (left < 0 || left >= width || top < 0 || top >= height) {
    throw Problem{"This place is not in the last picture, which is " + std::to_string(width) +
                  " x " + std::to_string(height) + " pixels."};
  }
  constexpr double kMiddle = 0.5; // Of the pixel.
  return {(left + kMiddle) / width, (top + kMiddle) / height};
}

} // namespace agent
