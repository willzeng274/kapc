#pragma once

#include <input/injector.hpp>
#include <video/screen.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace attached {

// Phones and tablets that this computer can reach, by cable or on the same network. They cannot
// run kapc themselves, so this computer shares their screens like its own ones. For each kind there
// is a helper, which is a program of its own that knows how to talk to them. See helper.hpp.
class Devices {
public:
  // The helpers that came with this program.
  Devices();
  explicit Devices(std::vector<std::filesystem::path> helpers);
  ~Devices();
  Devices(const Devices&) = delete;
  Devices& operator=(const Devices&) = delete;

  // Whether to look for any. Without this there are none.
  void look(bool on);
  [[nodiscard]] std::vector<video::Screen> screens() const;

  // Pictures of one, until what it returns is gone. onPicture is called on another thread, and
  // gets nothing when it ended. Nothing if there is no such device.
  [[nodiscard]] std::shared_ptr<void> show(std::uint32_t screen,
                                           video::Capture::OnPicture onPicture);
  [[nodiscard]] std::optional<input::Injector> injector(std::uint32_t screen);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace attached
