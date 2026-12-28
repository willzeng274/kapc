#pragma once

#include "devices.hpp"

#include <nlohmann/json_fwd.hpp>

#include <map>
#include <mutex>
#include <optional>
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
  Server(Devices& devices, std::vector<std::string> addresses, Ports ports = Ports::none);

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
  // False if there is no such step.
  bool step(const std::string& device, const std::string& what, const nlohmann::json& given);
  [[nodiscard]] nlohmann::json show(const std::string& device, const video::Picture& picture);
  // In pixels of the last whole picture that the agent got of this device.
  [[nodiscard]] Point pointIn(const std::string& device, const nlohmann::json& given,
                              const char* x = "x", const char* y = "y") const;

  Devices& devices_;
  const std::vector<std::string> addresses_;
  const Ports ports_;
  mutable std::mutex mutex_;                 // For these.
  std::map<std::string, video::Size> sizes_; // By id.
};

} // namespace agent
