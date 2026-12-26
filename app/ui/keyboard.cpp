#include "keyboard.hpp"

#include <algorithm>
#include <optional>

namespace app {
namespace {

constexpr input::Key kEscape = 0x70029;
constexpr input::Key kControls[]{0x700E0, 0x700E4};
constexpr input::Key kOptions[]{0x700E2, 0x700E6};

// SDL numbers keys like USB does, except for those that control sound.
std::optional<input::Key> toKey(const SDL_Scancode code) {
  switch (code) {
  case SDL_SCANCODE_VOLUMEUP:
    return 0xC00E9;
  case SDL_SCANCODE_VOLUMEDOWN:
    return 0xC00EA;
  case SDL_SCANCODE_MUTE:
    return 0xC00E2;
  case SDL_SCANCODE_MEDIA_PLAY_PAUSE:
    return 0xC00CD;
  case SDL_SCANCODE_MEDIA_NEXT_TRACK:
    return 0xC00B5;
  case SDL_SCANCODE_MEDIA_PREVIOUS_TRACK:
    return 0xC00B6;
  default:
    return code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_RGUI
               ? std::optional{0x70000 | static_cast<input::Key>(code)}
               : std::nullopt;
  }
}

} // namespace

Keyboard::Keyboard(Node& node, const net::Key& computer, SDL_Window* const window,
                   std::function<void()> onRelease)
    : node_{node}, computer_{computer}, window_{window}, onRelease_{std::move(onRelease)} {}

Keyboard::~Keyboard() {
  turn(false);
}

void Keyboard::turn(const bool on) {
  if (on == on_) {
    return;
  }
  on_ = on;
#ifdef __APPLE__
  grab_ = on ? std::make_unique<input::KeyGrab>(
                   [this](const input::Key key, const bool down) { send(key, down); })
             : nullptr;
#else
  SDL_SetWindowKeyboardGrab(window_, on);
#endif
  if (!on) {
    // Whoever let go of them here is not heard there any more.
    while (!held_.empty()) {
      send(*held_.begin(), false);
    }
  }
}

void Keyboard::handle(const SDL_KeyboardEvent& event) {
#ifdef __APPLE__
  if (grab_ && grab_->works()) {
    return; // It sent this already.
  }
#endif
  if (const auto key = toKey(event.scancode); on_ && key) {
    send(*key, event.down);
  }
}

void Keyboard::send(const input::Key key, const bool down) {
  {
    const std::lock_guard lock{mutex_};
    const auto holds = [&](const auto& keys) {
      return std::ranges::any_of(keys, [&](const auto each) { return held_.contains(each); });
    };
    if (down && key == kEscape && holds(kControls) && holds(kOptions)) {
      return onRelease_();
    }
    if (down) {
      held_.insert(key);
    } else {
      held_.erase(key);
    }
  }
  node_.act(computer_,
            [key, down](auto& session, auto& link) { session.controller().key(key, down, link); });
}

} // namespace app
