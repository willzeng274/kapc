#include "answers.hpp"

#include "devices.hpp"
#include "given.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace agent {
namespace {

using nlohmann::json;

const char* toText(const session::Allows allows) {
  switch (allows) {
  case session::Allows::no:
    return "ask";
  case session::Allows::yes:
    return "yes";
  case session::Allows::notTheSystem:
    return "blocked by its system";
  }
  return "unknown";
}

const char* toText(const app::Path path) {
  switch (path) {
  case app::Path::local:
    return "local";
  case app::Path::direct:
    return "direct";
  case app::Path::tailscale:
    return "tailscale";
  case app::Path::relay:
    return "relay";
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
    return "Exit code " + std::to_string(order.code) + ".";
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

// The same place, or the start of the letter that is there.
std::size_t toLetter(const std::string_view text, std::size_t at) {
  // In UTF-8, all bytes of a letter but the first look like this.
  while (at > 0 && at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) {
    --at;
  }
  return at;
}

} // namespace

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
  result["route"] = toText(device.path);
  result["delay_ms"] = std::chrono::round<std::chrono::milliseconds>(device.roundTrip).count();
  if (const auto& about = device.about) {
    const auto& status = about->status;
    result["system"] = status.system;
    if (status.isLocked) {
      result["locked"] = true;
    }
    if (status.battery) {
      result["battery"] =
          std::to_string(*status.battery) + (status.isCharging ? "% charging" : "%");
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
  if (device.screens.size() > 1) {
    for (const auto& screen : device.screens) {
      result["screens"].push_back({{"screen", screen.id}, {"name", screen.name}});
    }
  }
  return result;
}

std::string toPlain(const std::string_view output) {
  constexpr char kEscape = '\x1B';
  constexpr char kBell = '\a';
  std::string plain;
  std::size_t line = 0; // Where the last one starts.
  bool isWrittenOver = false;
  for (std::size_t at = 0; at < output.size(); ++at) {
    const char letter = output[at];
    if (letter == kEscape && at + 1 < output.size()) {
      const char kind = output[++at];
      if (kind == '[') { // Up to a letter, as in ECMA-48.
        while (++at < output.size() && (output[at] < '@' || output[at] > '~')) {
        }
      } else if (kind == ']') { // Such as a title. Ends with a bell or another escape.
        while (++at < output.size() && output[at] != kBell && output[at] != kEscape) {
        }
        at += at + 1 < output.size() && output[at] == kEscape ? 1 : 0;
      }
    } else if (letter == '\r') {
      isWrittenOver = true;
    } else if (letter == '\n') {
      plain += letter;
      line = plain.size();
      isWrittenOver = false;
    } else if (letter == '\t' || static_cast<unsigned char>(letter) >= ' ') {
      if (std::exchange(isWrittenOver, false)) {
        plain.resize(line);
      }
      plain += letter;
    }
  }
  return plain;
}

std::string describe(const session::Order& order, const std::optional<std::uint64_t> from) {
  // A long output is shown from both ends, because the reason of a mistake can be at either.
  constexpr std::size_t kEnd = 8'000;
  constexpr std::size_t kMost = 2 * kEnd;
  const std::string_view output{order.output};
  const auto end = order.from + output.size();
  auto next = end;
  std::string shown;
  if (from) {
    const auto start = static_cast<std::size_t>(std::clamp(*from, order.from, end) - order.from);
    const auto last = toLetter(output, std::min(start + kMost, output.size()));
    shown = toPlain(output.substr(start, last - start));
    next = order.from + last;
  } else if (output.size() <= kMost) {
    shown = toPlain(output);
  } else {
    const auto first = toLetter(output, kEnd);
    const auto last = toLetter(output, output.size() - kEnd);
    shown = toPlain(output.substr(0, first)) + "\n[" + std::to_string(last - first) +
            " bytes left out, from " + std::to_string(order.from + first) + "]\n" +
            toPlain(output.substr(last));
  }
  if (!from && order.from > 0) {
    shown = "[the first " + std::to_string(order.from) + " bytes are gone]\n" + shown;
  }
  if (!shown.empty() && shown.back() != '\n') {
    shown += '\n';
  }
  shown += toText(order);
  // Whoever has seen all of it does not need these any more.
  const bool isAll = order.isOver() && next == end && (from || output.size() <= kMost);
  if (!isAll) {
    shown += " id: " + toHex(order.id);
    shown += next > 0 ? ", from: " + std::to_string(next) : "";
  }
  return shown;
}

} // namespace agent
