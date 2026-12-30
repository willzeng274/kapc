#include <behind/behind.hpp>

#include "own_desktop_linux.hpp"
#include "sway_linux.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

namespace behind {
namespace {

using namespace std::chrono_literals;
using elements::Problem;
using input::Button;

constexpr auto kHold = 30ms;
constexpr auto kFrame = 16ms;

std::optional<SwayAddress> swayOfPerson() {
  const char* const display = std::getenv("WAYLAND_DISPLAY");
  const char* const socket = std::getenv("SWAYSOCK");
  return display == nullptr || socket == nullptr
             ? std::nullopt
             : std::optional{SwayAddress{.display = display, .socket = socket}};
}

// On Linux only the desktop can give a program a mouse of its own. Sway does. Where people use
// another one, the program has its apps on a Sway that nobody sees.
class Linux final : public Hands {
public:
  video::Picture picture(const elements::Window& window) override {
    const auto target = find(window);
    return target.sway.picture(target.window);
  }

  void click(const elements::Window& window, const Place& at, const Button button,
             const int times) override {
    const auto target = find(window);
    moveTo(target, at);
    for (int time = 0; time < times; ++time) {
      for (const bool down : {true, false}) {
        std::this_thread::sleep_for(kHold);
        target.sway.button(button, down);
      }
    }
  }

  void point(const elements::Window& window, const Place& at) override { moveTo(find(window), at); }

  void drag(const elements::Window& window, const Place& from, const Place& to) override {
    constexpr int kSteps = 20;
    const auto target = find(window);
    moveTo(target, from);
    std::this_thread::sleep_for(kHold);
    target.sway.button(Button::left, true);
    try {
      for (int step = 1; step <= kSteps; ++step) {
        std::this_thread::sleep_for(kFrame);
        const double part = static_cast<double>(step) / kSteps;
        moveTo(target, {std::lerp(from.x, to.x, part), std::lerp(from.y, to.y, part)});
      }
    } catch (const Problem&) {
      target.sway.button(Button::left, false);
      throw;
    }
    std::this_thread::sleep_for(kHold);
    target.sway.button(Button::left, false);
  }

  void scroll(const elements::Window& window, const Place& at, const int right,
              const int down) override {
    const auto target = find(window);
    moveTo(target, at);
    target.sway.scroll(right, down);
  }

  void press(const elements::Window& window, const std::vector<input::Key>& keys) override {
    withKeyboard(window).press(keys);
  }
  void write(const elements::Window& window, const std::string& text) override {
    withKeyboard(window).write(text);
  }

  void open(const std::string& app, const std::string& what) override {
    const auto command = commandFor(app, what);
    own().run("exec " + command);
  }

private:
  struct Target {
    Sway& sway;
    Sway::Window window;
  };

  Sway& own() {
    const auto& address = OwnDesktop::shared().address();
    if (!own_ || ownSocket_ != address.socket) { // A new one if the last ended.
      own_ = std::make_unique<Sway>(address, std::string{});
      ownSocket_ = address.socket;
    }
    return *own_;
  }

  Target find(const elements::Window& window) {
    if (OwnDesktop::isRunning()) {
      auto& sway = own();
      if (auto found = sway.find(window.process, window.title)) {
        if (!found->isVisible || !sway.hasKeyboard(*found)) {
          sway.run("[con_id=" + std::to_string(found->id) + "] focus");
          std::this_thread::sleep_for(kSettle);
          found = sway.find(window.process, window.title);
        }
        if (found) {
          return {sway, *found};
        }
      }
    }
    if (const auto address = swayOfPerson()) {
      if (!persons_) {
        persons_ = std::make_unique<Sway>(*address, "kap");
      }
      if (const auto found = persons_->find(window.process, window.title)) {
        if (!found->isVisible) {
          throw Problem{
              "this window is on another workspace, so bring it to the front, or open the "
              "app anew"};
        }
        return {*persons_, *found};
      }
    }
    throw Problem{"on this desktop only elements can be used behind others. Open the app anew, "
                  "which nobody sees, or bring this window to the front and go on without it"};
  }

  static void moveTo(const Target& target, const Place& at) {
    const double x = target.window.left + at.x * target.window.width;
    const double y = target.window.top + at.y * target.window.height;
    // Each time, because the person can put something there at any moment.
    if (!target.sway.isOnTop(target.window, x, y)) {
      throw Problem{"another window is above this place"};
    }
    target.sway.move(x, y);
  }

  Sway& withKeyboard(const elements::Window& window) {
    const auto target = find(window);
    if (!target.sway.hasKeyboard(target.window)) {
      throw Problem{"this window does not have your keyboard yet, so click into it first"};
    }
    return target.sway;
  }

  static constexpr auto kSettle = 100ms;
  std::unique_ptr<Sway> persons_;
  std::unique_ptr<Sway> own_;
  std::string ownSocket_;
};

} // namespace

std::unique_ptr<Hands> Hands::make() {
  return std::make_unique<Linux>();
}

} // namespace behind
