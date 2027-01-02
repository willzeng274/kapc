#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace attached {

// A program that knows one kind of device. It ends when its input does.
//
// "HELPER watch FOLDER" writes a list of all devices whenever it changes, with an empty line at the
// end. It may keep what it has to remember about a device in FOLDER/IDENTIFIER. Each line has
// these, with tabs between them:
//   an identifier, "cable", "wifi" or "elsewhere", the width and height in pixels, how many pixels
//   are one unit of its apps, its system with the version, and its name.
// It reads one command.
//   places ADDRESS...   Where devices of the same person are online, for example in a VPN. One
//                       with a port is the way to all ports of a device, as kWayToPhone says.
//
// "HELPER use IDENTIFIER FOLDER" writes the pictures of one device, each as
//   its length (32 bits, little endian), a byte about it, and then the video. That byte is 1 if
//   the picture does not need an earlier one, and 2 more if it is H.264 and not H.265.
// It reads one command on each line. Places are from 0 to 1, from the top left.
//   show on|off         Whether pictures are wanted.
//   whole               The next one must not need an earlier one.
//   move X Y            The mouse, which is a finger once it is pressed.
//   press down|up
//   scroll RIGHT DOWN   In parts of the screen.
//   pinch LARGER        By a part of the size.
//   key USAGE down|up   As on a USB keyboard.
//   write TEXT          With \n for a new line and \\ for a backslash.
//   home, apps          The home screen, and everything that is open.
class Helper {
public:
  // What it wrote. Empty once it ended, which is the last call. On another thread.
  using OnOutput = std::function<void(std::vector<std::byte>)>;

  virtual ~Helper() = default; // Ends it. onOutput is not called afterwards.
  virtual void tell(const std::string& line) = 0;
  [[nodiscard]] virtual bool isRunning() const = 0;
};

[[nodiscard]] std::unique_ptr<Helper> startHelper(const std::filesystem::path& program,
                                                  const std::vector<std::string>& words,
                                                  Helper::OnOutput onOutput);

// The helpers that came with this program.
[[nodiscard]] std::vector<std::filesystem::path> helpers();

} // namespace attached
