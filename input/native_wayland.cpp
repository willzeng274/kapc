#include "native_wayland.hpp"

#include <desktop/portal.hpp>

#include <linux/input-event-codes.h>

#include <utility>

namespace input {
namespace {

class Wayland final : public Injector::Native {
public:
  [[nodiscard]] bool isAllowed() const override { return portal_.usesInput(); }
  void move(const double x, const double y, const std::set<Button>&) override {
    portal_.move(x, y);
  }
  void moveBy(const int right, const int down, const std::set<Button>&) override {
    portal_.moveBy(right, down);
  }
  void button(const Button button, const bool down, int) override {
    constexpr int kCodes[]{0, BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
    portal_.button(kCodes[static_cast<std::size_t>(button)], down);
  }
  void scroll(const int right, const int down, const bool smooth) override {
    if (smooth) {
      constexpr double kPixels = static_cast<double>(kPixelsInStep) / kScrollStep;
      return portal_.scrollBy(right * kPixels, down * kPixels);
    }
    // Only whole steps, so the rest is kept for the next time.
    right_ += right;
    down_ += down;
    portal_.scroll(right_ / kScrollStep, down_ / kScrollStep);
    right_ %= kScrollStep;
    down_ %= kScrollStep;
  }
  void key(const int code, Key, const bool down, const bool repeats) override {
    if (!repeats) { // The desktop repeats a key that stays down by itself.
      portal_.key(code, down);
    }
  }
  void write(const std::string& text) override {
    for (std::size_t at = 0; at < text.size();) {
      portal_.write(static_cast<std::uint32_t>(takeSymbol(text, at)));
    }
  }

private:
  desktop::Portal& portal_{desktop::Portal::shared()};
  int right_{};
  int down_{};
};

} // namespace

std::unique_ptr<Injector::Native> makeWayland() {
  if (!desktop::Portal::shared().usesInput()) {
    return nullptr;
  }
  return std::make_unique<Wayland>();
}

unsigned long takeSymbol(const std::string& text, std::size_t& at) {
  const auto first = static_cast<unsigned char>(text[at++]);
  const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
  unsigned long letter = more == 0 ? first : first & (0x3FU >> more);
  for (int rest = 0; rest < more && at < text.size(); ++rest) {
    letter = letter << 6 | (static_cast<unsigned char>(text[at++]) & 0x3FU);
  }
  // Latin 1 has the same numbers, and the rest starts here.
  constexpr unsigned long kUnicode = 0x01000000;
  constexpr unsigned long kLatin = 0x100;
  return letter < kLatin ? letter : kUnicode | letter;
}

} // namespace input
