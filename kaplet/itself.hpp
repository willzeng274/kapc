#pragma once

namespace kaplet {

// macOS thinks that a program started from a terminal acts for the terminal, asks whether
// that may see the screen, and then allows it to every program in there. This starts the
// program once more in its own name, in the same process. Does nothing elsewhere, or if it
// is so already.
void actForItself(char** arguments);

// macOS tells a process only once whether it may see the screen. With this argument the
// program just ends, with 0 if it may.
inline constexpr const char* kMaySeeScreen = "--may-see-screen";
// Whether starting again would help. Always false elsewhere.
[[nodiscard]] bool wouldSeeScreen();
// Before anything can take the place of this program, so that startAgain finds what does.
void rememberItself();
// As if it was just started, without any arguments, in the same terminal. Only returns if that
// fails.
void startAgain();

} // namespace kaplet
