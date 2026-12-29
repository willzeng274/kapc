#pragma once

#include "devices.hpp"
#include "outline.hpp"
#include "secrets.hpp"

#include <image/image.hpp>
#include <nlohmann/json_fwd.hpp>

#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace agent {

// Lets an agent use the devices through the Model Context Protocol
// (https://modelcontextprotocol.io), which most of them know.
class Server {
public:
  // Which ports of this computer a device may lead to.
  enum class Ports {
    none,
    // Whoever passes the calls on names them in `target`, and lets no agent do that. For a
    // computer that several people share.
    given,
    any,
  };
  // The addresses at which devices can reach this computer.
  Server(Devices& devices, std::vector<std::string> addresses, Ports ports = Ports::none,
         Secrets::Get secrets = {}, std::set<std::string> anywhere = {});

  // What a message has to wait for: the ones before it with the same answer here. Nothing
  // for most. Only what is done on the screen of a device has to stay in order.
  [[nodiscard]] std::string queueOf(const std::string& message);
  // Takes one message and gives the answer, if there is one. From any thread.
  [[nodiscard]] std::optional<std::string> handle(const std::string& message);

private:
  [[nodiscard]] nlohmann::json answer(const nlohmann::json& id, const std::string& method,
                                      const nlohmann::json& given);
  [[nodiscard]] nlohmann::json call(const std::string& tool, const nlohmann::json& given);
  [[nodiscard]] nlohmann::json list();
  [[nodiscard]] nlohmann::json invite();
  [[nodiscard]] nlohmann::json openPort(const std::string& device, const nlohmann::json& given);
  [[nodiscard]] nlohmann::json run(const std::string& device, const nlohmann::json& given);
  [[nodiscard]] nlohmann::json share(const std::string& device, const nlohmann::json& given);
  [[nodiscard]] nlohmann::json look(const std::string& device, const nlohmann::json& given);
  // Does several things, and shows what came of it.
  [[nodiscard]] nlohmann::json use(const std::string& device, const nlohmann::json& given);
  // The windows, or what is in one.
  [[nodiscard]] nlohmann::json read(const std::string& device, const nlohmann::json& given);
  // Only what changed since the last time, unless all of it is wanted.
  [[nodiscard]] std::string changesIn(const std::string& device, std::uint32_t window);
  [[nodiscard]] nlohmann::json outlineOf(const std::string& device, std::uint32_t window, bool all);
  [[nodiscard]] bool isOpen(const std::string& device, std::uint32_t window);
  // An element that a step is about.
  struct Target {
    std::uint32_t window{};
    std::uint32_t element{};
  };
  // By its number in a window, or by what it is. Then it waits until there is one.
  [[nodiscard]] Target targetIn(const std::string& device, std::optional<std::uint32_t> window,
                                const nlohmann::json& given);
  [[nodiscard]] static Devices::Wanted wantedIn(std::optional<std::uint32_t> window,
                                                const nlohmann::json& element);
  // Until something is there, or is gone, or looks different than before. False if it was not in
  // time.
  bool wait(const std::string& device, std::optional<std::uint32_t>& window,
            const nlohmann::json& given, std::optional<video::Picture> before);
  [[nodiscard]] bool knowsWindows(const std::string& device);
  // All windows there. From now on the agent knows them.
  std::vector<elements::Window> windowsOf(const std::string& device);
  // Those that the agent does not know yet, such as a question that a click opened. With what is
  // in it, if it is only one of the same app.
  [[nodiscard]] nlohmann::json newWindows(const std::string& device, std::uint32_t window);
  // False if there is no such step. Elements are in that window, which is set by one that was
  // found by what it is.
  bool step(const std::string& device, std::optional<std::uint32_t>& window,
            const std::string& what, const nlohmann::json& given);
  // Where that is in the newest picture, which can have more pixels than the agent saw.
  [[nodiscard]] image::Part partIn(const std::string& device, const nlohmann::json& given,
                                   video::Size whole) const;
  // Throws a Problem if someone could read a secret in a picture of this device.
  void checkForSecrets(const std::string& device);
  [[nodiscard]] nlohmann::json show(const std::string& device, const video::Picture& picture);
  [[nodiscard]] nlohmann::json showWindow(const std::string& device, std::uint32_t window);
  // In pixels of the last whole picture that the agent got of this device, or of this window.
  [[nodiscard]] Point pointIn(const std::string& device, const nlohmann::json& given,
                              const char* x = "x", const char* y = "y",
                              std::uint32_t window = 0) const;
  // Only for that window. False if there is no such step.
  bool stepIn(const std::string& device, std::uint32_t window, const std::string& what,
              const nlohmann::json& given);

  Devices& devices_;
  const std::vector<std::string> addresses_;
  const Ports ports_;
  mutable std::mutex mutex_; // For these.
  // Of the last pictures, by the id of the device and the window, which is 0 for the screen.
  std::map<std::pair<std::string, std::uint32_t>, video::Size> sizes_;
  // What the agent read last, by the id of the device and the window.
  std::map<std::pair<std::string, std::uint32_t>, std::vector<Line>> outlines_;
  // The windows that the agent knows, by the id of the device.
  std::map<std::string, std::set<std::uint32_t>> windows_;
  // Where a secret was put, by the id of the device.
  std::map<std::string, std::set<std::uint32_t>> withSecret_;
  Secrets secrets_;
};

} // namespace agent
