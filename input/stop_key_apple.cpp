#include <input/stop_key.hpp>

#include <Carbon/Carbon.h>

#include <utility>

namespace input {

// macOS sends these to a program that handles its events, and asks for no permission.
struct StopKey::State {
  EventHandlerRef handler{};
  EventHotKeyRef key{};
  bool wasPressed{};
};

StopKey::StopKey() : state_{std::make_unique<State>()} {
  constexpr EventTypeSpec kPressed{kEventClassKeyboard, kEventHotKeyPressed};
  InstallApplicationEventHandler(
      [](EventHandlerCallRef, EventRef, void* const state) -> OSStatus {
        static_cast<State*>(state)->wasPressed = true;
        return noErr;
      },
      1, &kPressed, state_.get(), &state_->handler);
  constexpr EventHotKeyID kId{'kapl', 1};
  RegisterEventHotKey(kVK_Escape, controlKey | optionKey | cmdKey, kId, GetApplicationEventTarget(),
                      0, &state_->key);
}
StopKey::~StopKey() {
  if (state_->key != nullptr) {
    UnregisterEventHotKey(state_->key);
  }
  RemoveEventHandler(state_->handler);
}
bool StopKey::works() const {
  return state_->key != nullptr;
}
bool StopKey::wasPressed() {
  return std::exchange(state_->wasPressed, false);
}

} // namespace input
