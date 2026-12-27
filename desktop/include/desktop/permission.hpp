#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace desktop {

// What a system asks the user before a program may do it.
enum class Permission : std::uint8_t {
  seeScreen,
  useInput,
  microphone,
  localNetwork,
  // Windows of programs that run as administrator. Only on Windows.
  administrators,
};

enum class State : std::uint8_t {
  allowed,
  missing,    // Until the user allows it.
  impossible, // Whatever the user does.
};
struct Need {
  Permission permission{};
  State state{};
  std::string name; // As the system calls it.
  std::string why;
  std::string help;  // What to do if it is not allowed.
  bool isOptional{}; // Most things work without.
};
// All that this system asks for, or that does not work here. So it can be empty.
[[nodiscard]] std::vector<Need> needs();

// Also if this system never asks for it.
[[nodiscard]] bool isAllowed(Permission permission);
// Starts this program once more as administrator, which Windows asks about. False if the
// user does not want that, and elsewhere. Otherwise this one has to end.
[[nodiscard]] bool startAsAdministrator();
// Asks the first time. After that it opens the settings, because macOS does not
// ask twice.
void ask(Permission permission);
// Where it can be taken back.
void openSettings(Permission permission);

[[nodiscard]] bool startsAtLogin();
// False if it did not work.
bool setStartsAtLogin(bool starts);

// Calls it whenever the user comes to this program, for example by its icon in the
// Dock. Only on macOS, where that is how to get a closed window back.
void onActivate(std::function<void()> activate);

// A device for other programs on macOS, that sounds like the microphone of the
// computer that uses this one.
[[nodiscard]] bool hasMicrophoneDevice();
// macOS asks for the password. False if it did not work.
bool installMicrophoneDevice();

} // namespace desktop
