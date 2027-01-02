#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Turns what a helper is told into what the server of scrcpy understands. Its messages are in
// server/src/main/java/com/genymobile/scrcpy/control/ControlMessageReader.java, version 5.2.
namespace android {

using Bytes = std::vector<std::byte>;

struct Size {
  std::uint16_t width{};
  std::uint16_t height{};
  bool operator==(const Size&) const = default;
};

// Of the picture, in the video that it sends now.
class Control {
public:
  // Before anything else. Android shows no keyboard of its own while this one is there.
  [[nodiscard]] static Bytes plugInKeyboard();
  [[nodiscard]] static Bytes askForWhole();
  void resize(const Size size) { size_ = size; }
  void setDensity(const double perUnit) { perUnit_ = perUnit; }

  // For one line, as in helper.hpp. Empty if it means nothing here.
  [[nodiscard]] Bytes read(std::string_view line);
  // Lifts what is still down.
  [[nodiscard]] Bytes letGo();

private:
  struct Place {
    double x{0.5};
    double y{0.5};
  };
  enum class Touch : std::uint8_t { down, up, move };

  void touch(Bytes& to, Touch what, std::int64_t finger, Place at) const;
  void put(Bytes& to, Place at) const;
  void press(Bytes& to, std::uint32_t key) const;
  void pinch(Bytes& to, double larger);
  [[nodiscard]] Bytes write(const std::string& text) const;
  [[nodiscard]] Bytes keys() const;

  Size size_{};
  double perUnit_{1};
  Place at_{};
  bool isDown_{};
  std::optional<double> apart_; // While two fingers are down.
  std::set<unsigned> held_;
};

} // namespace android
