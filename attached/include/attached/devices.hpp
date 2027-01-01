#pragma once

#include <input/injector.hpp>
#include <video/screen.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace attached {

struct Device {
  std::string id;
  std::string name;
  std::string system; // With its version.
  bool byCable{};
  video::Screen screen;
  bool operator==(const Device&) const = default;
};

// Phones and tablets that this computer can reach, by cable, on the same network, or at an address
// that someone knows. They do not let
// kapc on them share their screen, so this computer does it. For each kind there is a helper, which
// is a program of its own that knows how to talk to them. See helper.hpp.
class Devices {
public:
  // The helpers that came with this program.
  Devices();
  explicit Devices(std::vector<std::filesystem::path> helpers);
  ~Devices();
  Devices(const Devices&) = delete;
  Devices& operator=(const Devices&) = delete;

  // Whether to look for any, and the folder for what has to be remembered about them. Without this
  // there are none.
  void look(bool on, const std::filesystem::path& folder = {});
  // Where they may be if they are not here. Only devices of the same person, because they are
  // asked.
  void lookAt(std::vector<std::string> addresses);
  [[nodiscard]] std::vector<Device> list() const;

  // Pictures of one, until what it returns is gone. onPicture is called on another thread, and
  // gets nothing when it ended. Nothing if there is no such device.
  [[nodiscard]] std::shared_ptr<void> show(const std::string& id,
                                           video::Capture::OnPicture onPicture);
  [[nodiscard]] std::optional<input::Injector> injector(const std::string& id);
  // Where the mouse is that someone uses it with, in the units of its apps.
  [[nodiscard]] std::pair<double, double> pointer(const std::string& id) const;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace attached
