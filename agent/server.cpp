#include "server.hpp"

#include "answers.hpp"
#include "given.hpp"
#include "keys.hpp"
#include "outline.hpp"
#include "tools.hpp"

#include <journal/journal.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <iterator>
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
constexpr const char* kNothingChanged = "Nothing changed in this window.";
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

// In seconds. Clients of MCP give up on an answer after 60, and need some for everything else.
constexpr std::int64_t kLongestWait = 50;

// It is the same for as long as this runs.
json lasting(json result) {
  constexpr int kHour = 60 * 60 * 1000; // In milliseconds.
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

int scrolledIn(const json& given, const char* const name) {
  constexpr std::int64_t kMost = 100; // Steps of a mouse wheel
  return static_cast<int>(std::clamp(numberIn(given, name, 0), -kMost, kMost));
}
int timesIn(const json& given) {
  return static_cast<int>(std::clamp<std::int64_t>(numberIn(given, "times", 1), 1, 3));
}
std::vector<input::Key> keysIn(const json& given) {
  auto keys = toKeys(textIn(given, "keys"));
  if (!keys) {
    throw Problem{"These are not keys. Write them like enter, cmd+c or ctrl+shift+t."};
  }
  return std::move(*keys);
}

json toJson(const image::Image& image) {
  return {{"type", "image"}, {"data", image::toBase64(image.jpeg)}, {"mimeType", "image/jpeg"}};
}

// Letters that are not UTF-8 can come from the name of a device, or from a command.
std::string write(const json& what) {
  return what.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string nameOf(const elements::Window& window) {
  return std::to_string(window.id) + " " + window.app + ": " + window.title;
}

json serverInfo() {
  return {{"name", "kapc"}, {"version", KAPC_VERSION}};
}
json capabilities() {
  return {{"tools", json::object()}};
}

} // namespace

Server::Server(Devices& devices, std::vector<std::string> addresses, const Ports ports,
               Secrets::Get secrets, std::set<std::string> anywhere)
    : devices_{devices}, addresses_{std::move(addresses)}, ports_{ports},
      secrets_{std::move(secrets), std::move(anywhere)} {}

std::string Server::queueOf(const std::string& message) {
  constexpr std::array<std::string_view, 9> kOnScreen{"look", "read",   "use",   "click", "move",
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
  for (auto& part : result["content"]) { // Also what a command wrote, or an error says.
    if (part.contains("text")) {
      part["text"] = secrets_.hide(part["text"].get<std::string>());
    }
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
  if (tool == "read") {
    return read(device, given);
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
  std::optional<std::uint32_t> window;
  if (!step(device, window, tool, given)) {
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
  std::optional<std::uint32_t> window;
  if (given.contains("window")) {
    window = idIn(given, "window");
  }
  if (isIn(given, "go_on", false)) {
    devices_.goOn(device);
  }
  if (window && !knowsWindows(device)) {
    windowsOf(device);
  }
  const auto before = devices_.newest(device);
  auto beforeStep = before; // The last one that did something.
  std::string late;         // A step that waited for nothing.
  bool opened = false;      // Something, in a window that has no number yet.
  bool usedPlace = false;   // Of a window. What changed there may be no element.
  std::size_t done = 0;
  for (const auto& each : *steps) {
    try {
      if (!each.is_object() || each.size() != 1) {
        throw Problem{"It has to be one thing, such as {\"click\": {\"x\": 1, \"y\": 2}}."};
      }
      const auto [what, with] = *each.items().begin();
      const auto input = with.is_string() ? json{{what == "press" ? "keys" : "text", with}} : with;
      if (what == "wait") {
        if (!wait(device, window, input, beforeStep)) {
          late = "Step " + std::to_string(done + 1) + " waited, but it did not happen in time.";
          late += done + 1 < steps->size() ? " Those after it were not done.\n" : "\n";
          break;
        }
      } else {
        beforeStep = devices_.newest(device);
        usedPlace = usedPlace || (window && input.contains("x"));
        opened = opened || what == "open";
        if (!step(device, window, what, input)) {
          throw Problem{"There is no step called " + what + "."};
        }
      }
    } catch (const std::exception& error) {
      throw Problem{"Step " + std::to_string(done + 1) + " did not work. " + error.what() +
                    (done > 0 ? " Those before it were done." : "") +
                    (window ? changesIn(device, *window) : "")};
    }
    ++done;
  }
  const auto answer = [&]() -> json {
    if (window) {
      try {
        auto result = outlineOf(device, *window, false);
        if (usedPlace) {
          for (auto& each : showWindow(device, *window)) {
            result.push_back(std::move(each));
          }
        }
        return result;
      } catch (const Problem&) {
        if (isOpen(device, *window)) {
          throw;
        }
        return json::array({text("Done. This window is closed now.")});
      }
    }
    if (opened) {
      return read(device, json::object());
    }
    const auto after = devices_.look(device, std::nullopt);
    if (before && image::looksSame(*before, after)) {
      return json::array({text("Done. The screen looks the same as before.")});
    }
    return show(device, after);
  };
  auto result = answer();
  if (window) {
    for (auto& each : newWindows(device, *window)) {
      result.push_back(std::move(each));
    }
  }
  if (!late.empty()) {
    result.insert(result.begin(), text(late));
  }
  return result;
}

// What someone has to know who tries again.
std::string Server::changesIn(const std::string& device, const std::uint32_t window) {
  try {
    const auto lines = outlineOf(device, window, false).at(0).at("text").get<std::string>();
    return lines == kNothingChanged ? "" : "\n" + lines;
  } catch (const std::exception&) {
    return {}; // It is closed, or cannot be read.
  }
}

json Server::read(const std::string& device, const json& given) {
  if (given.contains("window")) {
    return outlineOf(device, idIn(given, "window"), isIn(given, "all", false));
  }
  std::string lines;
  for (const auto& window : windowsOf(device)) {
    lines += nameOf(window) + (window.isFront ? " (in front)\n" : "\n");
  }
  return json::array({text(lines.empty() ? "There are no windows." : lines)});
}

bool Server::knowsWindows(const std::string& device) {
  const std::scoped_lock lock{mutex_};
  return windows_.contains(devices_.idFor(device));
}

std::vector<elements::Window> Server::windowsOf(const std::string& device) {
  auto all = devices_.windows(device);
  std::set<std::uint32_t> ids;
  std::ranges::transform(all, std::inserter(ids, ids.end()), &elements::Window::id);
  const std::scoped_lock lock{mutex_};
  windows_[devices_.idFor(device)] = std::move(ids);
  return all;
}

json Server::newWindows(const std::string& device, const std::uint32_t window) {
  std::set<std::uint32_t> known;
  {
    const std::scoped_lock lock{mutex_};
    known = windows_[devices_.idFor(device)];
  }
  auto all = windowsOf(device);
  const auto used = std::ranges::find(all, window, &elements::Window::id);
  const auto app = used == all.end() ? std::string{} : used->app;
  std::erase_if(all, [&](const auto& each) { return known.contains(each.id); });
  auto result = json::array();
  for (const auto& each : all) {
    result.push_back(text("New window: " + nameOf(each) + "\n"));
  }
  if (all.size() == 1 && all.front().app == app) {
    result.push_back(outlineOf(device, all.front().id, true).front());
  }
  return result;
}

json Server::outlineOf(const std::string& device, const std::uint32_t window, const bool all) {
  auto tree = devices_.read(device, window);
  for (auto& element : tree.elements) { // Before anything is made shorter.
    element.name = secrets_.hide(std::move(element.name));
    element.value = secrets_.hide(std::move(element.value));
  }
  auto now = outline(tree);
  const std::pair key{devices_.idFor(device), window};
  std::vector<Line> before;
  {
    const std::scoped_lock lock{mutex_};
    before = std::exchange(outlines_[key], now);
  }
  auto lines = all || before.empty() ? toText(now) : changes(before, now);
  if (lines.empty()) {
    lines =
        now.empty() ? "This app does not say what is in its window. Use look." : kNothingChanged;
  }
  if (!tree.isWhole) {
    lines += "There is more, which is left out.\n";
  }
  return json::array({text(lines)});
}

Devices::Wanted Server::wantedIn(const std::optional<std::uint32_t> window, const json& element) {
  Devices::Wanted wanted{.window = window.value_or(0),
                         .app = element.contains("app") ? textIn(element, "app") : std::string{},
                         .name = element.contains("name") ? textIn(element, "name") : std::string{},
                         .steady = std::chrono::milliseconds{std::clamp<std::int64_t>(
                             numberIn(element, "steady_ms", 0), 0, kLongestWait * 1000)},
                         .most = std::chrono::seconds{std::clamp<std::int64_t>(
                             numberIn(element, "seconds", 5), 0, kLongestWait)}};
  if (!wanted.app.empty()) {
    wanted.window = 0;
  }
  if (element.contains("role")) {
    const auto name = textIn(element, "role");
    for (auto role = elements::Role::other; role <= elements::Role::web;
         role = static_cast<elements::Role>(static_cast<int>(role) + 1)) {
      if (elements::nameOf(role) == name) {
        wanted.role = role;
      }
    }
    if (!wanted.role) {
      throw Problem{"There is no role called " + name + ". They are as in the answers of read."};
    }
  }
  if (wanted.name.empty() && !wanted.role) {
    throw Problem{"An element needs its number, or a name, or a role."};
  }
  return wanted;
}

Server::Target Server::targetIn(const std::string& device,
                                const std::optional<std::uint32_t> window, const json& given) {
  const auto& element = given["element"];
  if (element.is_object()) {
    const auto found = devices_.await(device, wantedIn(window, element));
    if (!found.happened) {
      throw Problem{"There was no such element in time."};
    }
    return {.window = found.window, .element = found.element};
  }
  if (!window) {
    throw Problem{"The number of an element needs the window that it is in, next to steps."};
  }
  return {.window = *window, .element = idIn(given, "element")};
}

bool Server::wait(const std::string& device, std::optional<std::uint32_t>& window,
                  const json& given, std::optional<video::Picture> before) {
  if (given.contains("element")) {
    auto element = objectIn(given, "element");
    if (given.contains("seconds")) {
      element["seconds"] = given["seconds"];
    }
    auto wanted = wantedIn(window, element);
    wanted.isGone = isIn(given, "gone", false);
    const auto awaited = devices_.await(device, wanted);
    if (awaited.window != 0) {
      window = awaited.window;
    }
    return awaited.happened;
  }
  const bool isForPerson = isIn(given, "person", false);
  const std::chrono::seconds most{std::clamp<std::int64_t>(
      numberIn(given, "seconds", isForPerson ? kLongestWait : 5), 0, kLongestWait)};
  if (isForPerson) {
    return devices_.awaitTurn(device, most);
  }
  const auto part = given.contains("part") ? objectIn(given, "part") : json{};
  return devices_.awaitPicture(device, most, [&](const video::Picture& now) {
    if (!before) {
      before = now;
    }
    return part.is_null() ? !image::looksSame(*before, now)
                          : !image::looksSame(*before, now, partIn(device, part, now.size()));
  });
}

bool Server::isOpen(const std::string& device, const std::uint32_t window) {
  const auto open = devices_.windows(device);
  return std::ranges::find(open, window, &elements::Window::id) != open.end();
}

bool Server::stepIn(const std::string& device, const std::uint32_t window, const std::string& what,
                    const json& given) {
  using Guest = session::ElementsGuest;
  const auto place = [&](const char* const x = "x", const char* const y = "y") {
    const auto point = pointIn(device, given, x, y, window);
    return behind::Place{point.x, point.y};
  };
  const auto use = [&](const Devices::Use& wanted) { devices_.use(device, window, wanted); };
  if (what == "click") {
    use(Guest::Click{.at = place(), .button = buttonIn(given), .times = timesIn(given)});
  } else if (what == "drag") {
    use(Guest::Drag{.from = place(), .to = place("to_x", "to_y")});
  } else if (what == "scroll") {
    use(Guest::Scrolling{.at = place(),
                         .right = scrolledIn(given, "right") * input::kScrollStep,
                         .down = scrolledIn(given, "down") * input::kScrollStep});
  } else if (what == "press") {
    use(keysIn(given));
  } else if (what == "write") {
    use(textIn(given, "text"));
  } else if (what == "front") {
    use(Guest::ToFront{});
  } else if (what == "move") {
    use(Guest::Point{.at = place()});
  } else {
    return false;
  }
  return true;
}

bool Server::step(const std::string& device, std::optional<std::uint32_t>& window,
                  const std::string& what, const json& given) {
  using elements::Act;
  if (given.contains("element")) {
    if (what != "click" && what != "fill" && what != "write" && what != "secret") {
      throw Problem{"This step is for places, and not for elements."};
    }
    // Before anything waits, so that a mistake costs nothing.
    const auto secret = what == "secret" ? secrets_.get(textIn(given, "name")) : std::string{};
    const auto target = targetIn(device, window, given);
    window = target.window;
    if (what == "click") {
      const bool opensMenu = buttonIn(given) == input::Button::right;
      devices_.act(device, target.window, target.element, opensMenu ? Act::menu : Act::press);
    } else if (what == "fill") {
      devices_.act(device, target.window, target.element, Act::fill, textIn(given, "text"));
    } else if (what == "write") {
      devices_.type(device, target.window, target.element, textIn(given, "text"), false);
    } else {
      {
        const std::scoped_lock lock{mutex_};
        withSecret_[devices_.idFor(device)].insert(target.window);
      }
      devices_.type(device, target.window, target.element, secret,
                    !secrets_.mayGoAnywhere(textIn(given, "name")));
    }
    return true;
  }
  if (what == "open") {
    // Alone, a word is an app.
    const auto wordIn = [&](const char* const name) {
      return given.contains(name) ? textIn(given, name) : std::string{};
    };
    const session::ElementsGuest::Open open{
        .app = given.contains("text") ? wordIn("text") : wordIn("app"), .what = wordIn("what")};
    if (open.app.empty() && open.what.empty()) {
      throw Problem{"It needs an app, or what to open."};
    }
    devices_.use(device, 0, open);
    return true;
  }
  if (what == "secret" || what == "fill") {
    throw Problem{"It needs the element that it goes into."};
  }
  if (window) {
    return stepIn(device, *window, what, given);
  }
  if (what == "click") {
    devices_.click(device, pointIn(device, given), buttonIn(given), timesIn(given));
  } else if (what == "move") {
    devices_.move(device, pointIn(device, given));
  } else if (what == "drag") {
    devices_.drag(device, pointIn(device, given), pointIn(device, given, "to_x", "to_y"));
  } else if (what == "scroll") {
    devices_.scroll(device, pointIn(device, given), scrolledIn(given, "right"),
                    scrolledIn(given, "down"));
  } else if (what == "write") {
    devices_.write(device, textIn(given, "text"));
  } else if (what == "press") {
    devices_.press(device, keysIn(given));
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
  constexpr std::int64_t kLongest = 24 * 60; // A day. It can be opened again.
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
  const std::chrono::seconds patience{
      std::clamp<std::int64_t>(numberIn(given, "wait", 30), 0, kLongestWait)};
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
  // A hundred years. Clocks cannot count to every number that fits here.
  constexpr std::int64_t kLongest = 24 * 365 * 100;
  if (const auto hours = numberIn(given, "hours", 0); hours > 0) {
    time = std::chrono::hours{std::min(hours, kLongest)};
  }
  const bool isAllowed = devices_.share(device, {*invitation,
                                                 {.screen = isIn(given, "screen", true),
                                                  .mouse = isIn(given, "input", true),
                                                  .keys = isIn(given, "input", true),
                                                  .clipboard = false,
                                                  .shell = isIn(given, "commands", false)},
                                                 time});
  return json::array({text(isAllowed ? "Shared. The device connects to the other agent by itself."
                                     : "The person at " + device +
                                           " is asked whether you may share it. After a yes, it "
                                           "connects to the other agent by itself.")});
}

json Server::look(const std::string& device, const json& given) {
  if (given.contains("window")) {
    if (given.contains("part")) {
      throw Problem{"A part is only of the whole screen."};
    }
    return showWindow(device, idIn(given, "window"));
  }
  std::optional<std::uint32_t> screen;
  if (const auto number = numberIn(given, "screen", -1); number >= 0) {
    screen = static_cast<std::uint32_t>(std::min<std::int64_t>(number, UINT32_MAX));
  }
  const auto picture = devices_.look(device, screen);
  const auto part = given.find("part");
  if (part == given.end()) {
    return show(device, picture);
  }
  checkForSecrets(device);
  return json::array({toJson(image::toImage(picture, partIn(device, *part, picture.size())))});
}

image::Part Server::partIn(const std::string& device, const json& given,
                           const video::Size whole) const {
  const auto [width, height] = whole;
  const auto first = pointIn(device, given);
  const auto seen = image::sizeFor(whole);
  const auto wanted = [&](const char* const name, const int most, const int all) {
    const auto pixels = std::clamp<std::int64_t>(numberIn(given, name, most), 1, most);
    return static_cast<int>(pixels * all / most);
  };
  const int left = static_cast<int>(first.x * width);
  const int top = static_cast<int>(first.y * height);
  return {.left = left,
          .top = top,
          .width = std::clamp(wanted("width", seen.width, width), 1, width - left),
          .height = std::clamp(wanted("height", seen.height, height), 1, height - top)};
}

void Server::checkForSecrets(const std::string& device) {
  std::set<std::uint32_t> windows;
  {
    const std::scoped_lock lock{mutex_};
    windows = withSecret_[devices_.idFor(device)];
  }
  for (const auto window : windows) {
    elements::Tree tree;
    try {
      tree = devices_.read(device, window);
    } catch (const Problem&) {
      if (isOpen(device, window)) {
        throw Problem{"There is no picture now, because nothing says whether a secret can be read "
                      "in it. Try again."};
      }
      const std::scoped_lock lock{mutex_}; // It is closed.
      withSecret_[devices_.idFor(device)].erase(window);
    }
    for (const auto& element : tree.elements) {
      if (secrets_.areIn(element.value) || secrets_.areIn(element.name)) {
        throw Problem{"There is no picture now, because a secret can be read in a " +
                      std::string{elements::nameOf(element.role)} +
                      " there. Hide it first. The rest did work."};
      }
    }
  }
}

json Server::show(const std::string& device, const video::Picture& picture) {
  checkForSecrets(device);
  const auto image = image::toImage(picture);
  {
    const std::scoped_lock lock{mutex_};
    sizes_[{devices_.idFor(device), 0}] = image.size;
  }
  return json::array({toJson(image), text(std::to_string(image.size.width) + " x " +
                                          std::to_string(image.size.height) + " pixels")});
}

json Server::showWindow(const std::string& device, const std::uint32_t window) {
  checkForSecrets(device);
  const auto image = devices_.look(device, window);
  {
    const std::scoped_lock lock{mutex_};
    sizes_[{devices_.idFor(device), window}] = image.size;
  }
  return json::array({toJson(image), text("window " + std::to_string(window) + ", " +
                                          std::to_string(image.size.width) + " x " +
                                          std::to_string(image.size.height) + " pixels")});
}

Point Server::pointIn(const std::string& device, const json& given, const char* const x,
                      const char* const y, const std::uint32_t window) const {
  const auto id = devices_.idFor(device);
  const std::scoped_lock lock{mutex_};
  const auto size = sizes_.find({id, window});
  if (size == sizes_.end()) {
    throw Problem{"Take a picture of " + (window == 0 ? device : "this window") +
                  " first, because places are in its pixels."};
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
