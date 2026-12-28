#include "server.hpp"

#include "answers.hpp"
#include "given.hpp"
#include "image.hpp"
#include "keys.hpp"
#include "tools.hpp"

#include <journal/journal.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <string_view>
#include <utility>

namespace agent {
namespace {

using nlohmann::json;

// Since this version each message says by itself which one it speaks.
constexpr std::string_view kProtocol = "2026-07-28";
// Before that, both sides agreed on one of these at the start.
constexpr std::array<std::string_view, 4> kOlder{"2025-11-25", "2025-06-18", "2025-03-26",
                                                 "2024-11-05"};
constexpr const char* kVersionField = "io.modelcontextprotocol/protocolVersion";
constexpr const char* kServerField = "io.modelcontextprotocol/serverInfo";

// JSON-RPC 2.0, 5.1, and the last one is from MCP.
constexpr int kNotJson = -32700;
constexpr int kNoSuchMethod = -32601;
constexpr int kWrongParameters = -32602;
constexpr int kNoSuchVersion = -32022;

constexpr const char* kInstructions =
    "Lets you see and use the devices of the person you work for. Places are in pixels of the last "
    "whole picture. If someone has to allow something first, tell the person and try again later.";

json text(const std::string& what) {
  return {{"type", "text"}, {"text", what}};
}

json success(const json& id, json result) {
  result["resultType"] = "complete";
  return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
}

// It is the same for as long as this runs.
json lasting(json result) {
  constexpr int kHour = 60 * 60 * 1000;
  result["ttlMs"] = kHour;
  result["cacheScope"] = "public";
  return result;
}

json failure(const json& id, const int code, const std::string& what, const json& data = {}) {
  json error{{"code", code}, {"message", what}};
  if (!data.is_null()) {
    error["data"] = data;
  }
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", error}};
}

// The object with that name, or an empty one.
json objectIn(const json& given, const char* const name) {
  const auto found = given.is_object() ? given.find(name) : given.end();
  return found != given.end() && found->is_object() ? *found : json::object();
}
std::string wordIn(const json& given, const char* const name) {
  const auto found = given.find(name);
  return found != given.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

json toJson(const Image& image) {
  return {{"type", "image"}, {"data", toBase64(image.jpeg)}, {"mimeType", "image/jpeg"}};
}

// Letters that are not UTF-8 can come from the name of a device, or from a command.
std::string write(const json& what) {
  return what.dump(-1, ' ', false, json::error_handler_t::replace);
}

json serverInfo() {
  return {{"name", "kapc"}, {"version", KAPC_VERSION}};
}
json capabilities() {
  return {{"tools", json::object()}};
}

} // namespace

Server::Server(Devices& devices, std::vector<std::string> addresses, const Ports ports)
    : devices_{devices}, addresses_{std::move(addresses)}, ports_{ports} {}

std::string Server::queueOf(const std::string& message) {
  constexpr std::array<std::string_view, 8> kOnScreen{"look", "use",    "click", "move",
                                                      "drag", "scroll", "write", "press"};
  const auto given = objectIn(json::parse(message, nullptr, false), "params");
  const auto device = wordIn(objectIn(given, "arguments"), "device");
  const bool isOnScreen = std::ranges::find(kOnScreen, wordIn(given, "name")) != kOnScreen.end();
  return isOnScreen ? devices_.idFor(device) : std::string{};
}

std::optional<std::string> Server::handle(const std::string& message) {
  const auto request = json::parse(message, nullptr, false);
  if (!request.is_object()) {
    return write(failure(nullptr, kNotJson, "This is not a message in JSON."));
  }
  if (!request.contains("id")) {
    return std::nullopt; // Only tells something.
  }
  const auto& id = request["id"];
  try {
    return write(answer(id, wordIn(request, "method"), objectIn(request, "params")));
  } catch (const std::exception& error) {
    return write(failure(id, kWrongParameters, error.what()));
  }
}

json Server::answer(const json& id, const std::string& method, const json& given) {
  const auto version = wordIn(objectIn(given, "_meta"), kVersionField);
  if (!version.empty() && version != kProtocol) {
    return failure(id, kNoSuchVersion, "Unsupported protocol version",
                   {{"supported", json::array({kProtocol})}, {"requested", version}});
  }
  if (method == "server/discover") {
    return success(id, lasting({{"supportedVersions", json::array({kProtocol})},
                                {"capabilities", capabilities()},
                                {"_meta", {{kServerField, serverInfo()}}},
                                {"instructions", kInstructions}}));
  }
  if (method == "initialize") {
    const auto wanted = std::ranges::find(kOlder, wordIn(given, "protocolVersion"));
    return success(id, {{"protocolVersion", wanted == kOlder.end() ? kOlder.front() : *wanted},
                        {"capabilities", capabilities()},
                        {"serverInfo", serverInfo()},
                        {"instructions", kInstructions}});
  }
  if (method == "ping") {
    return success(id, json::object());
  }
  if (method == "tools/list") {
    return success(id, lasting({{"tools", tools(ports_ != Ports::none)}}));
  }
  if (method != "tools/call") {
    return failure(id, kNoSuchMethod, "There is no method called " + method + ".");
  }
  const auto tool = wordIn(given, "name");
  const auto start = net::Clock::now();
  json result;
  try {
    result["content"] = call(tool, objectIn(given, "arguments"));
  } catch (const std::exception& error) { // The agent can do something about these.
    result = {{"content", json::array({text(error.what())})}, {"isError", true}};
  }
  journal::write(
      "tool",
      {{"name", tool}, {"ms", net::Clock::now() - start}, {"worked", !result.contains("isError")}});
  return success(id, std::move(result));
}

json Server::call(const std::string& tool, const json& given) {
  if (tool == "devices") {
    return list();
  }
  if (tool == "invite") {
    return invite();
  }
  const auto device = textIn(given, "device");
  if (tool == "look") {
    return look(device, given);
  }
  if (tool == "use") {
    return use(device, given);
  }
  if (tool == "run") {
    return run(device, given);
  }
  if (tool == "end_command") {
    devices_.stopCommand(device, commandIn(given));
    return json::array({text("It is told to end.")});
  }
  if (tool == "stop") {
    devices_.stop(device);
    return json::array({text("Stopped.")});
  }
  if (tool == "share") {
    return share(device, given);
  }
  if (tool == "forget") {
    devices_.forget(device);
    return json::array({text("Removed.")});
  }
  if (tool == "open_port" && ports_ != Ports::none) {
    return openPort(device, given);
  }
  if (tool == "close_port" && ports_ != Ports::none) {
    devices_.closePort(device, portIn(given, "port_there"));
    return json::array({text("Closed.")});
  }
  // Each step also works alone, for programs that do not know `use`.
  if (!step(device, tool, given)) {
    throw Problem{"There is no tool called " + tool + "."};
  }
  return look(device, json::object());
}

json Server::use(const std::string& device, const json& given) {
  constexpr std::size_t kMostSteps = 32; // More would take longer than anyone waits.
  const auto steps = given.find("steps");
  if (steps == given.end() || !steps->is_array() || steps->empty() || steps->size() > kMostSteps) {
    throw Problem{"steps has to be a list of 1 to " + std::to_string(kMostSteps) + " steps."};
  }
  const auto before = devices_.newest(device);
  std::size_t done = 0;
  for (const auto& each : *steps) {
    try {
      if (!each.is_object() || each.size() != 1) {
        throw Problem{"It has to be one thing, such as {\"click\": {\"x\": 1, \"y\": 2}}."};
      }
      const auto [what, with] = *each.items().begin();
      const auto input = with.is_string() ? json{{what == "press" ? "keys" : "text", with}} : with;
      if (!step(device, what, input)) {
        throw Problem{"There is no step called " + what + "."};
      }
    } catch (const std::exception& error) {
      throw Problem{"Step " + std::to_string(done + 1) + " did not work. " + error.what() +
                    (done > 0 ? " Those before it were done." : "")};
    }
    ++done;
  }
  const auto after = devices_.look(device, std::nullopt);
  if (before && looksSame(*before, after)) {
    return json::array({text("Done. The screen looks the same as before.")});
  }
  return show(device, after);
}

bool Server::step(const std::string& device, const std::string& what, const json& given) {
  constexpr std::int64_t kMostScrolled = 100; // Steps of a mouse wheel
  const auto scrolled = [&](const char* const name) {
    return static_cast<int>(std::clamp(numberIn(given, name, 0), -kMostScrolled, kMostScrolled));
  };
  if (what == "click") {
    const auto times = std::clamp<std::int64_t>(numberIn(given, "times", 1), 1, 3);
    devices_.click(device, pointIn(device, given), buttonIn(given), static_cast<int>(times));
  } else if (what == "move") {
    devices_.move(device, pointIn(device, given));
  } else if (what == "drag") {
    devices_.drag(device, pointIn(device, given), pointIn(device, given, "to_x", "to_y"));
  } else if (what == "scroll") {
    devices_.scroll(device, pointIn(device, given), scrolled("right"), scrolled("down"));
  } else if (what == "write") {
    devices_.write(device, textIn(given, "text"));
  } else if (what == "press") {
    const auto keys = toKeys(textIn(given, "keys"));
    if (!keys) {
      throw Problem{"These are not keys. Write them like enter, cmd+c or ctrl+shift+t."};
    }
    devices_.press(device, *keys);
  } else {
    return false;
  }
  return true;
}

json Server::list() {
  json result = json::array();
  for (const auto& device : devices_.list()) {
    result.push_back(describe(device));
  }
  return json::array(
      {text(result.empty() ? "There are no devices yet. Use invite to add one." : write(result))});
}

json Server::invite() {
  const auto invitation = session::toText(devices_.invite(addresses_));
  return json::array(
      {text("Give this to the person, and to nobody else:\n\n" + invitation +
            "\n\nOn the new device they paste it in kapc below Add a device, or write kaplet join "
            "and then this in a terminal.")});
}

json Server::openPort(const std::string& device, const json& given) {
  using State = session::PortGuest::State;
  const auto port = portIn(given, "port");
  if (ports_ == Ports::given && !given.contains("target")) {
    throw Problem{"Nothing says where this port leads to."};
  }
  const auto target = ports_ == Ports::given ? portIn(given, "target") : port;
  const auto there = given.contains("port_there") ? portIn(given, "port_there") : port;
  constexpr std::int64_t kLongest = 24 * 60;
  const std::chrono::minutes idle{
      std::clamp<std::int64_t>(numberIn(given, "minutes", 10), 1, kLongest)};
  const auto where = "localhost:" + std::to_string(there) + " on " + device;
  switch (devices_.openPort(device, there,
                            {.target = target, .what = textIn(given, "what"), .idle = idle})) {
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
    // Enough that no two are the same, and short to read. The rest stays zero.
    constexpr std::size_t kRandom = 6;
    net::fillRandom(std::as_writable_bytes(std::span{id}.first<kRandom>()));
  } else {
    throw Problem{"Give a command, or the id of one that was started."};
  }
  shell::Wish wish;
  if (isNew) {
    wish.command = textIn(given, "command");
  }
  if (given.contains("folder")) {
    const auto folder = textIn(given, "folder");
    wish.folder = std::u8string{folder.begin(), folder.end()};
  }
  constexpr std::int64_t kLongest = 60;
  const std::chrono::seconds patience{
      std::clamp<std::int64_t>(numberIn(given, "wait", 30), 0, kLongest)};
  std::optional<std::uint64_t> from;
  if (const auto wanted = numberIn(given, "from", -1); wanted >= 0) {
    from = static_cast<std::uint64_t>(wanted);
  }
  return json::array({text(describe(devices_.run(device, id, wish, patience), from))});
}

json Server::share(const std::string& device, const json& given) {
  const auto invitation = session::toInvitation(textIn(given, "invitation"));
  if (!invitation) {
    throw Problem{"This is not an invitation."};
  }
  std::optional<std::chrono::hours> time;
  constexpr std::int64_t kLongest = 24 * 365 * 100;
  if (const auto hours = numberIn(given, "hours", 0); hours > 0) {
    time = std::chrono::hours{std::min(hours, kLongest)};
  }
  const bool isAllowed = devices_.share(device, {*invitation,
                                                 {.screen = isIn(given, "screen", true),
                                                  .input = isIn(given, "input", true),
                                                  .clipboard = false,
                                                  .shell = isIn(given, "commands", false)},
                                                 time});
  return json::array({text(isAllowed ? "Shared. The device connects to the other agent by itself."
                                     : "The person at " + device +
                                           " is asked whether you may share it. After a yes, it "
                                           "connects to the other agent by itself.")});
}

json Server::look(const std::string& device, const json& given) {
  std::optional<std::uint32_t> screen;
  if (const auto number = numberIn(given, "screen", -1); number >= 0) {
    screen = static_cast<std::uint32_t>(std::min<std::int64_t>(number, UINT32_MAX));
  }
  const auto picture = devices_.look(device, screen);
  const auto part = given.find("part");
  if (part == given.end()) {
    return show(device, picture);
  }
  // Those of the picture itself, which can have more pixels than the agent saw.
  const auto [width, height] = picture.size();
  const auto first = pointIn(device, *part);
  const auto seen = sizeFor(picture.size());
  const auto wanted = [&](const char* const name, const int most, const int whole) {
    const auto pixels = std::clamp<std::int64_t>(numberIn(*part, name, most), 1, most);
    return static_cast<int>(pixels * whole / most);
  };
  const int left = static_cast<int>(first.x * width);
  const int top = static_cast<int>(first.y * height);
  const Part place{.left = left,
                   .top = top,
                   .width = std::clamp(wanted("width", seen.width, width), 1, width - left),
                   .height = std::clamp(wanted("height", seen.height, height), 1, height - top)};
  return json::array({toJson(toImage(picture, place))});
}

json Server::show(const std::string& device, const video::Picture& picture) {
  const auto image = toImage(picture);
  {
    const std::scoped_lock lock{mutex_};
    sizes_[devices_.idFor(device)] = image.size;
  }
  return json::array({toJson(image), text(std::to_string(image.size.width) + " x " +
                                          std::to_string(image.size.height) + " pixels")});
}

Point Server::pointIn(const std::string& device, const json& given, const char* const x,
                      const char* const y) const {
  const auto id = devices_.idFor(device);
  const std::scoped_lock lock{mutex_};
  const auto size = sizes_.find(id);
  if (size == sizes_.end()) {
    throw Problem{"Take a picture of " + device + " first, because places are in its pixels."};
  }
  const auto [width, height] = size->second;
  const auto left = numberIn(given, x, -1);
  const auto top = numberIn(given, y, -1);
  if (left < 0 || left >= width || top < 0 || top >= height) {
    throw Problem{"This place is not in the last picture, which is " + std::to_string(width) +
                  " x " + std::to_string(height) + " pixels."};
  }
  constexpr double kMiddle = 0.5; // Of the pixel.
  return {(static_cast<double>(left) + kMiddle) / width,
          (static_cast<double>(top) + kMiddle) / height};
}

} // namespace agent
