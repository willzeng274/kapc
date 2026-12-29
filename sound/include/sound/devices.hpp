#pragma once

#include <functional>
#include <memory>
#include <span>

namespace sound {

// Samples as in stream.hpp, any number of them, on another thread.
using OnSamples = std::function<void(std::span<const float>)>;
using Fill = std::function<void(std::span<float>)>;

// Works until the last copy is gone. After that nothing is called any more. It does
// not start at once, because macOS may have to ask the user first, and never if
// there is no such device or the user says no.
using Device = std::shared_ptr<void>;

// These need SDL, started with SDL_INIT_AUDIO and SDL_HINT_AUDIO_INCLUDE_MONITORS.

// What this computer plays, without what this program plays itself on macOS.
[[nodiscard]] Device recordSystem(OnSamples onSamples);
#ifdef __APPLE__
inline constexpr bool kSystemHasOurs = false;
#else
inline constexpr bool kSystemHasOurs = true;
#endif
[[nodiscard]] Device recordMicrophone(OnSamples onSamples);
[[nodiscard]] Device play(Fill fill);
// Other programs can record this like a microphone, if sound/driver is installed on
// macOS. Otherwise it is the same as play.
[[nodiscard]] Device playAsMicrophone(Fill fill);

} // namespace sound
