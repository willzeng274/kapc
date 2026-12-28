#include "server.hpp"

#include "image.hpp"
#include "keys.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <ctime>
#include <functional>
#include <iomanip>
#include <span>
#include <sstream>
#include <string_view>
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

json tools(const bool withPorts) {
  const Field device{"device", "string", "Its name or id, from devices"};
  const Field x{"x", "number", "Pixels from the left of the last picture"};
  const Field y{"y", "number", "Pixels from the top of the last picture"};
  auto all = json::array(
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
             {"commands", "boolean", "Let it run commands. false if left out", false},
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
       tool("run",
            "Runs a command in the shell of the person who is signed in there, without anything on "
            "the screen. Someone there is asked the first time. Comes back when it ends or after "
            "`wait`, and it goes on then: use this again with only the id to read more. It also "
            "goes on when the connection is lost. The last 1 MB of output is kept for a day, so "
            "write "
            "more than that to a file. On Windows the shell is PowerShell.",
            {device,
             {"command", "string", "What to run. Leave it out to look at one that was started",
              false},
             {"folder", "string", "Where. The home folder if left out", false},
             {"wait", "integer",
              "Seconds, at most 60. 30 if left out. 0 comes back at once, so that you can do "
              "something else meanwhile",
              false},
             {"id", "string",
              "32 hexadecimal digits. The same id never runs twice, so choose one yourself if you "
              "may have to send this again",
              false},
             {"from", "integer", "Read the output from there, as `next` said", false}}),
       tool("end_command", "Stops a command and everything that it started.",
            {device, {"id", "string", "From run"}}),
       tool("stop", "Stops using a device now. This happens by itself after a minute.", {device})});
  if (withPorts) {
    all.push_back(
        tool("open_port",
             "Makes a port on the localhost of the device lead to the same port on your own "
             "localhost. Use it to show the person something that you run, or when a sign-in in "
             "their browser comes back to localhost or 127.0.0.1 and a program of yours waits for "
             "it. The program has to be running already. Someone there is asked once for each "
             "port. It closes when nobody uses it for a while.",
             {device,
              {"port", "integer", "On your localhost, from 1024"},
              {"port_there", "integer", "On the device. The same if left out", false},
              {"what", "string", "What it is for, in a few words that the person understands"},
              {"minutes", "integer", "Closes after so long without use. 10 if left out", false}}));
    all.push_back(tool("close_port", "Closes a port that you opened there.",
                       {device, {"port_there", "integer", "On the device"}}));
  }
  return all;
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

std::string toHex(const session::CommandId& id) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  std::string text;
  for (const unsigned each : id) {
    text += kDigits[each >> 4];
    text += kDigits[each & 0xF];
  }
  return text;
}

session::CommandId commandIn(const json& given) {
  const auto text = stringIn(given, "id");
  session::CommandId id{};
  bool isRight = text.size() == 2 * id.size();
  for (std::size_t at = 0; isRight && at < id.size(); ++at) {
    const auto* const from = text.data() + 2 * at;
    const auto [end, error] = std::from_chars(from, from + 2, id[at], 16);
    isRight = error == std::errc{} && end == from + 2;
  }
  if (!isRight) {
    throw Problem{"The id has to be 32 hexadecimal digits."};
  }
  return id;
}

// What an agent needs to know about a command, besides its output.
std::string toText(const session::Order& order) {
  using State = session::Order::State;
  if (order.waits) {
    return "Waiting. Someone at the device is asked whether you may run commands there. It starts "
           "by itself after a yes. Tell the person, and look again later.";
  }
  switch (order.state) {
  case State::sent:
    return "Sent, but the device did not answer yet.";
  case State::running:
    return "Still running.";
  case State::exited:
    return "Ended with exit code " + std::to_string(order.code) + ".";
  case State::stopped:
    return "Stopped.";
  case State::notStarted:
    return "Not started. " + order.why;
  case State::unknown:
    return "The device does not have it any more. It may have run in part or completely, so check "
           "before you run it again.";
  }
  return {};
}

std::uint16_t portIn(const json& given, const char* const name) {
  constexpr int kFirst = 1024; // The ones before that belong to the system.
  constexpr int kLast = 65'535;
  const int port = numberIn(given, name, 0);
  if (port < kFirst || port > kLast) {
    throw Problem{std::string{name} + " has to be a port from 1024 to 65535."};
  }
  return static_cast<std::uint16_t>(port);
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
  std::tm parts{};
#ifdef _WIN32
  gmtime_s(&parts, &seconds);
#else
  gmtime_r(&seconds, &parts);
#endif
  std::ostringstream out;
  out << std::put_time(&parts, "%FT%TZ");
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
                        {"share", toText(about->share)},
                        {"commands", toText(about->shell)}};
  }
  for (const auto& [port, about] : device.portsThere) {
    if (about.state == session::PortGuest::State::open) {
      result["open_ports"].push_back(port);
    }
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

Server::Server(Devices& devices, std::vector<std::string> addresses, const Ports ports)
    : devices_{devices}, addresses_{std::move(addresses)}, ports_{ports} {}

std::string Server::queueOf(const std::string& message) {
  constexpr std::array<std::string_view, 7> kOnScreen{"look",   "click", "move", "drag",
                                                      "scroll", "write", "press"};
  const auto request = json::parse(message, nullptr, false);
  const auto isObject = [](const json& given, const char* const name) {
    return given.is_object() && given.contains(name) && given[name].is_object();
  };
  if (!isObject(request, "params") || !isObject(request["params"], "arguments")) {
    return {};
  }
  const auto name = request["params"].find("name");
  const auto device = request["params"]["arguments"].find("device");
  if (name == request["params"].end() || !name->is_string() ||
      std::ranges::find(kOnScreen, name->get<std::string>()) == kOnScreen.end() ||
      device == request["params"]["arguments"].end() || !device->is_string()) {
    return {};
  }
  return devices_.idFor(device->get<std::string>());
}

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
    return write(success(id, {{"tools", tools(ports_ != Ports::none)}}));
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
  if (tool == "run") {
    return run(device, given);
  }
  if (tool == "open_port" && ports_ != Ports::none) {
    return openPort(device, given);
  }
  if (tool == "close_port" && ports_ != Ports::none) {
    devices_.closePort(device, portIn(given, "port_there"));
    return json::array({text("Closed.")});
  }
  if (tool == "end_command") {
    devices_.stopCommand(device, commandIn(given));
    return json::array({text("It is told to end. Use run with its id to see how it did.")});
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

json Server::openPort(const std::string& device, const json& given) {
  using State = session::PortGuest::State;
  const auto port = portIn(given, "port");
  if (ports_ == Ports::given && !given.contains("target")) {
    throw Problem{"Nothing says where this port leads to."};
  }
  const auto target = ports_ == Ports::given ? portIn(given, "target") : port;
  const auto there = given.contains("port_there") ? portIn(given, "port_there") : port;
  constexpr int kLongest = 24 * 60;
  const std::chrono::minutes idle{std::clamp(numberIn(given, "minutes", 10), 1, kLongest)};
  const auto where = "localhost:" + std::to_string(there) + " on " + device;
  switch (devices_.openPort(device, there,
                            {.target = target, .what = stringIn(given, "what"), .idle = idle})) {
  case State::open:
    return json::array(
        {text("Open. " + where + " leads to your port " + std::to_string(port) + " now.")});
  case State::waits:
    return json::array({text("Waiting. Someone at the device is asked whether you may open this "
                             "port. It opens by itself after a yes. Tell the person.")});
  case State::taken:
    throw Problem{"Another program has " + where + ". Choose another port_there."};
  case State::refused:
    throw Problem{"Someone there said no to this port."};
  case State::asked:
  case State::closed:
    break;
  }
  throw Problem{"The device did not answer. It may have an older kapc."};
}

json Server::run(const std::string& device, const json& given) {
  const bool isNew = given.contains("command");
  session::CommandId id{};
  if (given.contains("id")) {
    id = commandIn(given);
  } else if (isNew) {
    net::fillRandom(std::as_writable_bytes(std::span{id}));
  } else {
    throw Problem{"Give a command, or the id of one that was started."};
  }
  shell::Wish wish;
  if (isNew) {
    wish.command = stringIn(given, "command");
  }
  if (given.contains("folder")) {
    const auto folder = stringIn(given, "folder");
    wish.folder = std::u8string{folder.begin(), folder.end()};
  }
  constexpr int kLongest = 60;
  const std::chrono::seconds patience{std::clamp(numberIn(given, "wait", 30), 0, kLongest)};
  const auto order = devices_.run(device, id, wish, patience);

  // A long output is shown from both ends, because the reason of a mistake can be at either.
  constexpr std::size_t kShown = 8'000;
  const auto end = order.from + order.output.size();
  std::string shown;
  if (const int from = numberIn(given, "from", -1); from >= 0) {
    const auto start = std::clamp<std::uint64_t>(static_cast<std::uint64_t>(from), order.from, end);
    shown = order.output.substr(static_cast<std::size_t>(start - order.from), 2 * kShown);
    if (const auto next = start + shown.size(); next < end) {
      shown += "\n(more, next: " + std::to_string(next) + ")";
    }
  } else if (order.output.size() <= 2 * kShown) {
    shown = order.output;
  } else {
    shown = order.output.substr(0, kShown) + "\n\n(" +
            std::to_string(order.output.size() - 2 * kShown) +
            " bytes left out, next: " + std::to_string(order.from + kShown) + ")\n\n" +
            order.output.substr(order.output.size() - kShown);
  }
  json parts = json::array();
  if (!shown.empty()) {
    parts.push_back(text(shown));
  }
  parts.push_back(text(toText(order) + "\nid: " + toHex(id) + ", next: " + std::to_string(end)));
  return parts;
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
  const bool isAllowed =
      devices_.share(device, {*invitation,
                              {.screen = sees,
                               .input = isIn(given, "input"),
                               .clipboard = false,
                               .shell = given.contains("commands") && isIn(given, "commands")},
                              time});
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
  {
    const std::lock_guard lock{mutex_};
    sizes_[device] = image.size;
  }
  return json::array(
      {{{"type", "image"}, {"data", toBase64(image.jpeg)}, {"mimeType", "image/jpeg"}},
       text(std::to_string(image.size.width) + " x " + std::to_string(image.size.height) +
            " pixels")});
}

Point Server::pointIn(const std::string& device, const json& given, const char* const x,
                      const char* const y) const {
  const std::lock_guard lock{mutex_};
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
