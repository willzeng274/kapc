#pragma once

#include <cstdint>
#include <functional>

namespace desktop {

// What macOS asks the user before a program may do it. Other systems do not.
enum class Permission : std::uint8_t { seeScreen, useInput, microphone, localNetwork };

[[nodiscard]] bool isAllowed(Permission permission);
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
