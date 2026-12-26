#include "application.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdlib>
#include <exception>
#include <filesystem>

namespace {

struct Options {
  std::filesystem::path folder;
  std::uint16_t port{app::kPort};
};

// A second folder and port give a second computer on the same one, for
// development: kapc <folder> <port>
Options read(const int count, char** const arguments) {
  if (count == 3) {
    return {app::toPath(arguments[1]), static_cast<std::uint16_t>(std::atoi(arguments[2]))};
  }
  char* const folder = SDL_GetPrefPath(nullptr, "kapc");
  Options options{.folder = app::toPath(folder == nullptr ? "" : folder)};
  SDL_free(folder);
  return options;
}

} // namespace

int main(const int count, char* arguments[]) {
  SDL_SetHint(SDL_HINT_AUDIO_INCLUDE_MONITORS, "1");
  SDL_SetHint(SDL_HINT_MAC_SCROLL_MOMENTUM, "1");
  // The first click into a window counts, as it does in the other computer.
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
  SDL_SetAppMetadata("kapc", KAPC_VERSION, KAPC_IDENTIFIER);
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "kapc", SDL_GetError(), nullptr);
    return 1;
  }
  int result = 0;
  try {
    const auto options = read(count, arguments);
    app::Application{options.folder / "settings", options.port}.run();
  } catch (const std::exception& error) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "kapc cannot start", error.what(), nullptr);
    result = 1;
  }
  SDL_Quit();
  return result;
}
