#pragma once

#include "node_thread.hpp"

#include <attached/devices.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <string>

namespace app {

// What a session with a phone shows and does, in place of this computer.
[[nodiscard]] session::Session::Parts
partsOfPhone(const std::shared_ptr<attached::Devices>& devices, const std::string& id);
[[nodiscard]] desktop::Status statusOfPhone(const attached::Device& device);

// Makes each phone that is connected to this computer one of its own for others, with its own key.
// Whoever may use this computer without asking may also use those, as much as this one, and hears
// of them from it. For the thread that handles events of the system.
class Phones {
public:
  // Both have to live longer. Each phone stores what it has to remember in the folder.
  Phones(NodeThread& host, std::shared_ptr<attached::Devices> devices, std::filesystem::path folder,
         std::uint16_t portOfOthers = kPort);
  ~Phones();

  // What the host knows.
  void set(const View& view);
  // Addresses of phones of the same person, which are not here now.
  void lookAt(std::vector<std::string> addresses);
  // Phones do not say when they come and go. Call it every second or so.
  void look();

private:
  struct Phone;
  void start(const attached::Device& device);
  // Who may use it, and how much.
  [[nodiscard]] std::map<net::Key, session::May> allowed() const;
  void introduce(Phone& phone);
  // Two computers can reach the same phone, and only one should share it.
  [[nodiscard]] bool isSharedElsewhere(const attached::Device& device) const;

  NodeThread& host_;
  const std::shared_ptr<attached::Devices> devices_;
  const std::filesystem::path folder_;
  const std::uint16_t portOfOthers_;
  View view_;
  std::vector<std::string> addresses_;
  std::map<std::string, std::unique_ptr<Phone>> phones_;
};

} // namespace app
