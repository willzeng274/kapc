#include "later.hpp"
#include "recording.hpp"

#include <string_view>

namespace sound {
namespace {

// With SDL_HINT_AUDIO_INCLUDE_MONITORS, SDL has a recording device for every speaker. It has the
// same name on Windows, and "Monitor of" in front of it on Linux.
SDL_AudioDeviceID findSpeaker() {
  const char* const name = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
  const std::string_view speaker{name == nullptr ? "" : name};
  int count = 0;
  SDL_AudioDeviceID* const devices = SDL_GetAudioRecordingDevices(&count);
  SDL_AudioDeviceID found = 0;
  for (int at = 0; at < count && found == 0; ++at) {
    const char* const device = SDL_GetAudioDeviceName(devices[at]);
    if (device != nullptr && !speaker.empty() && std::string_view{device}.ends_with(speaker)) {
      found = devices[at];
    }
  }
  SDL_free(devices);
  return found;
}

} // namespace

// It cannot leave out what this program plays itself, as macOS does.
Device recordSystem(OnSamples onSamples) {
  return later<std::span<const float>>(std::move(onSamples), [](OnSamples use) {
    return std::make_shared<Recording>(findSpeaker(), std::move(use));
  });
}

Device playAsMicrophone(Fill fill) {
  return play(std::move(fill));
}

} // namespace sound
